#!/usr/bin/env python3
"""生成 CPU 能力表（src/lang_cpu_tables.h）。

数据模型参考 NASM 的 insns.dat（每行指令标注所需 CPU 指令集）与
insns x86 的 CPU 型号表：指令只声明“所需的最低扩展”，CPU 型号与
指令集名则映射到“已启用的扩展集合”。

维护方式：

1. 新增或调整 CPU 型号：修改 CPUS。
2. 新增指令的扩展要求：修改 INSTRUCTIONS。
3. 运行 `python tools/gen_cpu_tables.py` 重新生成头文件。

生成文件纳入源码树，正常构建不依赖 Python；只有修改数据时才需要
重新生成。生成结果使用 LF 换行，保证跨平台一致。
"""

from __future__ import annotations

import sys
from pathlib import Path

OUT_PATH = Path(__file__).resolve().parent.parent / "src" / "lang_cpu_tables.h"

# ---------------------------------------------------------------------------
# 数据表
# ---------------------------------------------------------------------------

# 能力位：(键, 显示名)。键用于表内引用，显示名用于诊断信息。
# 顺序即累积顺序：靠后的扩展隐含前面所有扩展。
FEATURES = [
    ("cx8", "CX8"),
    ("cx16", "CX16"),
    ("sse", "SSE"),
    ("sse2", "SSE2"),
    ("sse3", "SSE3"),
    ("ssse3", "SSSE3"),
    ("sse41", "SSE4.1"),
    ("sse42", "SSE4.2"),
    ("rdtscp", "RDTSCP"),
    ("popcnt", "POPCNT"),
    ("movbe", "MOVBE"),
    ("abm", "ABM"),
    ("avx", "AVX"),
    ("xsave", "XSAVE"),
    ("rdrand", "RDRAND"),
    ("bmi1", "BMI1"),
    ("avx2", "AVX2"),
    ("rdseed", "RDSEED"),
    ("pku", "PKU"),
    ("avx512f", "AVX-512F"),
]

# CPU 型号与指令集名：(名称, 最高级别键)。
# 级别键必须出现在 FEATURES 中；该名称启用此级别及全部更低级别。
CPUS = [
    # 指令集级别
    ("cx8", "cx8"),
    ("cx16", "cx16"),
    ("sse", "sse"),
    ("sse2", "sse2"),
    ("sse3", "sse3"),
    ("ssse3", "ssse3"),
    ("sse4.1", "sse41"),
    ("sse4.2", "sse42"),
    ("rdtscp", "rdtscp"),
    ("popcnt", "popcnt"),
    ("movbe", "movbe"),
    ("abm", "abm"),
    ("avx", "avx"),
    ("xsave", "xsave"),
    ("rdrand", "rdrand"),
    ("bmi1", "bmi1"),
    ("avx2", "avx2"),
    ("rdseed", "rdseed"),
    ("pku", "pku"),
    ("avx512f", "avx512f"),

    # x86-64 基线（含 SSE2）
    ("x86-64", "sse2"),
    ("x64", "sse2"),
    ("generic64", "sse2"),
    ("baseline", "sse2"),

    # CPU 型号
    ("k8", "sse2"),
    ("k10", "sse3"),
    ("core2", "ssse3"),
    ("penryn", "sse41"),
    ("nehalem", "popcnt"),
    ("westmere", "popcnt"),
    ("sandybridge", "xsave"),
    ("ivybridge", "rdrand"),
    ("haswell", "avx2"),
    ("broadwell", "rdseed"),
    ("skylake", "pku"),
    ("kabylake", "pku"),
    ("coffeelake", "pku"),
    ("cometlake", "pku"),
    ("alderlake", "pku"),
    ("raptorlake", "pku"),
    ("skylake-avx512", "avx512f"),
    ("cascadelake", "avx512f"),
    ("icelake", "avx512f"),
    ("tigerlake", "avx512f"),
    ("sapphirerapids", "avx512f"),
    ("bulldozer", "xsave"),
    ("piledriver", "xsave"),
    ("steamroller", "xsave"),
    ("excavator", "xsave"),
    ("zen", "avx2"),
    ("zen2", "avx2"),
    ("zen3", "avx2"),
    ("zen4", "avx512f"),
]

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
    # SSE4.1
    ("roundss", "sse41"),
    ("roundsd", "sse41"),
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
]


# ---------------------------------------------------------------------------
# 校验与辅助
# ---------------------------------------------------------------------------

def normalize(name: str) -> str:
    """名称规范化：忽略大小写、'-'、'_' 与 '.'。"""
    return "".join(c for c in name.lower() if c not in "-_.")


def feat_ident(key: str) -> str:
    return "CPU_FEAT_" + "".join(c for c in key.upper() if c.isalnum())


def fail(msg: str) -> None:
    sys.stderr.write("gen_cpu_tables.py: %s\n" % msg)
    sys.exit(1)


def validate() -> None:
    feat_keys = [k for k, _ in FEATURES]
    if len(set(feat_keys)) != len(feat_keys):
        fail("duplicate feature key")
    if len(FEATURES) >= 32:
        fail("too many features for a 32-bit mask")

    seen = {}
    for name, level in CPUS:
        if level not in feat_keys:
            fail("cpu '%s' refers to unknown level '%s'" % (name, level))
        if normalize(name) == "all":
            fail("cpu name 'all' is reserved")
        key = normalize(name)
        if key in seen:
            fail("cpu '%s' duplicates '%s'" % (name, seen[key]))
        seen[key] = name

    seen = {}
    for mn, feat in INSTRUCTIONS:
        if feat not in feat_keys:
            fail("instruction '%s' refers to unknown feature '%s'" % (mn, feat))
        if mn != mn.lower() or not mn.isalnum():
            fail("instruction '%s' must be lowercase alphanumeric" % mn)
        if mn in seen:
            fail("instruction '%s' duplicates an earlier entry" % mn)
        seen[mn] = mn


def level_mask(index: int) -> str:
    names = [feat_ident(k) for k, _ in FEATURES[: index + 1]]
    return "(" + " | ".join(names) + ")"


# ---------------------------------------------------------------------------
# 代码生成
# ---------------------------------------------------------------------------

HEADER = """\
/* 自动生成文件，请勿手工编辑。
 * 生成器：tools/gen_cpu_tables.py
 * 重新生成：python tools/gen_cpu_tables.py
 *
 * 数据模型参考 NASM insns.dat：指令只声明所需的最低指令集扩展，
 * CPU 型号与指令集名映射到已启用的扩展集合。新增指令或 CPU 型号时
 * 只需修改生成器数据并重新运行，无需改动编译器源码。
 */
#ifndef TATUM_LANG_CPU_TABLES_H
#define TATUM_LANG_CPU_TABLES_H

#include <stdbool.h>
#include <stddef.h>

/* 指令集扩展能力位。x86-64 基线（整数、x87、SSE2）始终视为可用，
 * 因此表中只列出可能被 cpu 伪指令限制的扩展。 */
enum {
"""


def generate() -> str:
    lines = [HEADER]

    for i, (key, _) in enumerate(FEATURES):
        lines.append("    %s = 1u << %d,\n" % (feat_ident(key), i))
    lines.append("};\n\n")

    lines.append("/* 指令集级别是累积能力：较高级别包含所有较低级别。 */\n")
    for i, (key, _) in enumerate(FEATURES):
        lines.append("#define CPU_SET_%s %s\n"
                     % ("".join(c for c in key.upper() if c.isalnum()),
                        level_mask(i)))
    lines.append("\n")

    lines.append("typedef struct {\n"
                 "    const char *name;\n"
                 "    unsigned    feat;\n"
                 "} CpuDef;\n\n")
    lines.append("typedef struct {\n"
                 "    const char *mn;\n"
                 "    unsigned    feat;\n"
                 "} InsnCpuDef;\n\n")

    lines.append("/* CPU 型号与指令集名；查找时忽略大小写、'-'、'_' 与 '.'。 */\n")
    lines.append("static const CpuDef CPU_DEFS[] = {\n")
    for name, level in CPUS:
        lines.append('    {"%s", CPU_SET_%s},\n'
                     % (name, "".join(c for c in level.upper() if c.isalnum())))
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

static const CpuDef *cpu_lookup(const char *name) {
    for (size_t i = 0; i < sizeof CPU_DEFS / sizeof CPU_DEFS[0]; i++) {
        if (cpu_name_eq(CPU_DEFS[i].name, name)) {
            return &CPU_DEFS[i];
        }
    }
    return NULL;
}

static const char *cpu_feat_name(unsigned feat) {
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
static unsigned cpu_insn_feat(const char *mn) {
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
