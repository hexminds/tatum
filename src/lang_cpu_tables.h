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
    CPU_FEAT_CX8 = 1u << 0,
    CPU_FEAT_CX16 = 1u << 1,
    CPU_FEAT_SSE = 1u << 2,
    CPU_FEAT_SSE2 = 1u << 3,
    CPU_FEAT_SSE3 = 1u << 4,
    CPU_FEAT_SSSE3 = 1u << 5,
    CPU_FEAT_SSE41 = 1u << 6,
    CPU_FEAT_SSE42 = 1u << 7,
    CPU_FEAT_RDTSCP = 1u << 8,
    CPU_FEAT_POPCNT = 1u << 9,
    CPU_FEAT_MOVBE = 1u << 10,
    CPU_FEAT_ABM = 1u << 11,
    CPU_FEAT_AVX = 1u << 12,
    CPU_FEAT_XSAVE = 1u << 13,
    CPU_FEAT_RDRAND = 1u << 14,
    CPU_FEAT_BMI1 = 1u << 15,
    CPU_FEAT_AVX2 = 1u << 16,
    CPU_FEAT_RDSEED = 1u << 17,
    CPU_FEAT_PKU = 1u << 18,
    CPU_FEAT_AVX512F = 1u << 19,
};

/* 指令集级别是累积能力：较高级别包含所有较低级别。 */
#define CPU_SET_CX8 (CPU_FEAT_CX8)
#define CPU_SET_CX16 (CPU_FEAT_CX8 | CPU_FEAT_CX16)
#define CPU_SET_SSE (CPU_FEAT_CX8 | CPU_FEAT_CX16 | CPU_FEAT_SSE)
#define CPU_SET_SSE2 (CPU_FEAT_CX8 | CPU_FEAT_CX16 | CPU_FEAT_SSE | CPU_FEAT_SSE2)
#define CPU_SET_SSE3 (CPU_FEAT_CX8 | CPU_FEAT_CX16 | CPU_FEAT_SSE | CPU_FEAT_SSE2 | CPU_FEAT_SSE3)
#define CPU_SET_SSSE3 (CPU_FEAT_CX8 | CPU_FEAT_CX16 | CPU_FEAT_SSE | CPU_FEAT_SSE2 | CPU_FEAT_SSE3 | CPU_FEAT_SSSE3)
#define CPU_SET_SSE41 (CPU_FEAT_CX8 | CPU_FEAT_CX16 | CPU_FEAT_SSE | CPU_FEAT_SSE2 | CPU_FEAT_SSE3 | CPU_FEAT_SSSE3 | CPU_FEAT_SSE41)
#define CPU_SET_SSE42 (CPU_FEAT_CX8 | CPU_FEAT_CX16 | CPU_FEAT_SSE | CPU_FEAT_SSE2 | CPU_FEAT_SSE3 | CPU_FEAT_SSSE3 | CPU_FEAT_SSE41 | CPU_FEAT_SSE42)
#define CPU_SET_RDTSCP (CPU_FEAT_CX8 | CPU_FEAT_CX16 | CPU_FEAT_SSE | CPU_FEAT_SSE2 | CPU_FEAT_SSE3 | CPU_FEAT_SSSE3 | CPU_FEAT_SSE41 | CPU_FEAT_SSE42 | CPU_FEAT_RDTSCP)
#define CPU_SET_POPCNT (CPU_FEAT_CX8 | CPU_FEAT_CX16 | CPU_FEAT_SSE | CPU_FEAT_SSE2 | CPU_FEAT_SSE3 | CPU_FEAT_SSSE3 | CPU_FEAT_SSE41 | CPU_FEAT_SSE42 | CPU_FEAT_RDTSCP | CPU_FEAT_POPCNT)
#define CPU_SET_MOVBE (CPU_FEAT_CX8 | CPU_FEAT_CX16 | CPU_FEAT_SSE | CPU_FEAT_SSE2 | CPU_FEAT_SSE3 | CPU_FEAT_SSSE3 | CPU_FEAT_SSE41 | CPU_FEAT_SSE42 | CPU_FEAT_RDTSCP | CPU_FEAT_POPCNT | CPU_FEAT_MOVBE)
#define CPU_SET_ABM (CPU_FEAT_CX8 | CPU_FEAT_CX16 | CPU_FEAT_SSE | CPU_FEAT_SSE2 | CPU_FEAT_SSE3 | CPU_FEAT_SSSE3 | CPU_FEAT_SSE41 | CPU_FEAT_SSE42 | CPU_FEAT_RDTSCP | CPU_FEAT_POPCNT | CPU_FEAT_MOVBE | CPU_FEAT_ABM)
#define CPU_SET_AVX (CPU_FEAT_CX8 | CPU_FEAT_CX16 | CPU_FEAT_SSE | CPU_FEAT_SSE2 | CPU_FEAT_SSE3 | CPU_FEAT_SSSE3 | CPU_FEAT_SSE41 | CPU_FEAT_SSE42 | CPU_FEAT_RDTSCP | CPU_FEAT_POPCNT | CPU_FEAT_MOVBE | CPU_FEAT_ABM | CPU_FEAT_AVX)
#define CPU_SET_XSAVE (CPU_FEAT_CX8 | CPU_FEAT_CX16 | CPU_FEAT_SSE | CPU_FEAT_SSE2 | CPU_FEAT_SSE3 | CPU_FEAT_SSSE3 | CPU_FEAT_SSE41 | CPU_FEAT_SSE42 | CPU_FEAT_RDTSCP | CPU_FEAT_POPCNT | CPU_FEAT_MOVBE | CPU_FEAT_ABM | CPU_FEAT_AVX | CPU_FEAT_XSAVE)
#define CPU_SET_RDRAND (CPU_FEAT_CX8 | CPU_FEAT_CX16 | CPU_FEAT_SSE | CPU_FEAT_SSE2 | CPU_FEAT_SSE3 | CPU_FEAT_SSSE3 | CPU_FEAT_SSE41 | CPU_FEAT_SSE42 | CPU_FEAT_RDTSCP | CPU_FEAT_POPCNT | CPU_FEAT_MOVBE | CPU_FEAT_ABM | CPU_FEAT_AVX | CPU_FEAT_XSAVE | CPU_FEAT_RDRAND)
#define CPU_SET_BMI1 (CPU_FEAT_CX8 | CPU_FEAT_CX16 | CPU_FEAT_SSE | CPU_FEAT_SSE2 | CPU_FEAT_SSE3 | CPU_FEAT_SSSE3 | CPU_FEAT_SSE41 | CPU_FEAT_SSE42 | CPU_FEAT_RDTSCP | CPU_FEAT_POPCNT | CPU_FEAT_MOVBE | CPU_FEAT_ABM | CPU_FEAT_AVX | CPU_FEAT_XSAVE | CPU_FEAT_RDRAND | CPU_FEAT_BMI1)
#define CPU_SET_AVX2 (CPU_FEAT_CX8 | CPU_FEAT_CX16 | CPU_FEAT_SSE | CPU_FEAT_SSE2 | CPU_FEAT_SSE3 | CPU_FEAT_SSSE3 | CPU_FEAT_SSE41 | CPU_FEAT_SSE42 | CPU_FEAT_RDTSCP | CPU_FEAT_POPCNT | CPU_FEAT_MOVBE | CPU_FEAT_ABM | CPU_FEAT_AVX | CPU_FEAT_XSAVE | CPU_FEAT_RDRAND | CPU_FEAT_BMI1 | CPU_FEAT_AVX2)
#define CPU_SET_RDSEED (CPU_FEAT_CX8 | CPU_FEAT_CX16 | CPU_FEAT_SSE | CPU_FEAT_SSE2 | CPU_FEAT_SSE3 | CPU_FEAT_SSSE3 | CPU_FEAT_SSE41 | CPU_FEAT_SSE42 | CPU_FEAT_RDTSCP | CPU_FEAT_POPCNT | CPU_FEAT_MOVBE | CPU_FEAT_ABM | CPU_FEAT_AVX | CPU_FEAT_XSAVE | CPU_FEAT_RDRAND | CPU_FEAT_BMI1 | CPU_FEAT_AVX2 | CPU_FEAT_RDSEED)
#define CPU_SET_PKU (CPU_FEAT_CX8 | CPU_FEAT_CX16 | CPU_FEAT_SSE | CPU_FEAT_SSE2 | CPU_FEAT_SSE3 | CPU_FEAT_SSSE3 | CPU_FEAT_SSE41 | CPU_FEAT_SSE42 | CPU_FEAT_RDTSCP | CPU_FEAT_POPCNT | CPU_FEAT_MOVBE | CPU_FEAT_ABM | CPU_FEAT_AVX | CPU_FEAT_XSAVE | CPU_FEAT_RDRAND | CPU_FEAT_BMI1 | CPU_FEAT_AVX2 | CPU_FEAT_RDSEED | CPU_FEAT_PKU)
#define CPU_SET_AVX512F (CPU_FEAT_CX8 | CPU_FEAT_CX16 | CPU_FEAT_SSE | CPU_FEAT_SSE2 | CPU_FEAT_SSE3 | CPU_FEAT_SSSE3 | CPU_FEAT_SSE41 | CPU_FEAT_SSE42 | CPU_FEAT_RDTSCP | CPU_FEAT_POPCNT | CPU_FEAT_MOVBE | CPU_FEAT_ABM | CPU_FEAT_AVX | CPU_FEAT_XSAVE | CPU_FEAT_RDRAND | CPU_FEAT_BMI1 | CPU_FEAT_AVX2 | CPU_FEAT_RDSEED | CPU_FEAT_PKU | CPU_FEAT_AVX512F)

typedef struct {
    const char *name;
    unsigned    feat;
} CpuDef;

typedef struct {
    const char *mn;
    unsigned    feat;
} InsnCpuDef;

/* CPU 型号与指令集名；查找时忽略大小写、'-'、'_' 与 '.'。 */
static const CpuDef CPU_DEFS[] = {
    {"cx8", CPU_SET_CX8},
    {"cx16", CPU_SET_CX16},
    {"sse", CPU_SET_SSE},
    {"sse2", CPU_SET_SSE2},
    {"sse3", CPU_SET_SSE3},
    {"ssse3", CPU_SET_SSSE3},
    {"sse4.1", CPU_SET_SSE41},
    {"sse4.2", CPU_SET_SSE42},
    {"rdtscp", CPU_SET_RDTSCP},
    {"popcnt", CPU_SET_POPCNT},
    {"movbe", CPU_SET_MOVBE},
    {"abm", CPU_SET_ABM},
    {"avx", CPU_SET_AVX},
    {"xsave", CPU_SET_XSAVE},
    {"rdrand", CPU_SET_RDRAND},
    {"bmi1", CPU_SET_BMI1},
    {"avx2", CPU_SET_AVX2},
    {"rdseed", CPU_SET_RDSEED},
    {"pku", CPU_SET_PKU},
    {"avx512f", CPU_SET_AVX512F},
    {"x86-64", CPU_SET_SSE2},
    {"x64", CPU_SET_SSE2},
    {"generic64", CPU_SET_SSE2},
    {"baseline", CPU_SET_SSE2},
    {"k8", CPU_SET_SSE2},
    {"k10", CPU_SET_SSE3},
    {"core2", CPU_SET_SSSE3},
    {"penryn", CPU_SET_SSE41},
    {"nehalem", CPU_SET_POPCNT},
    {"westmere", CPU_SET_POPCNT},
    {"sandybridge", CPU_SET_XSAVE},
    {"ivybridge", CPU_SET_RDRAND},
    {"haswell", CPU_SET_AVX2},
    {"broadwell", CPU_SET_RDSEED},
    {"skylake", CPU_SET_PKU},
    {"kabylake", CPU_SET_PKU},
    {"coffeelake", CPU_SET_PKU},
    {"cometlake", CPU_SET_PKU},
    {"alderlake", CPU_SET_PKU},
    {"raptorlake", CPU_SET_PKU},
    {"skylake-avx512", CPU_SET_AVX512F},
    {"cascadelake", CPU_SET_AVX512F},
    {"icelake", CPU_SET_AVX512F},
    {"tigerlake", CPU_SET_AVX512F},
    {"sapphirerapids", CPU_SET_AVX512F},
    {"bulldozer", CPU_SET_XSAVE},
    {"piledriver", CPU_SET_XSAVE},
    {"steamroller", CPU_SET_XSAVE},
    {"excavator", CPU_SET_XSAVE},
    {"zen", CPU_SET_AVX2},
    {"zen2", CPU_SET_AVX2},
    {"zen3", CPU_SET_AVX2},
    {"zen4", CPU_SET_AVX512F},
};

/* 指令 -> 所需最低扩展；未列出的指令不做 cpu 限制。 */
static const InsnCpuDef INSN_CPU_DEFS[] = {
    {"addss", CPU_FEAT_SSE},
    {"subss", CPU_FEAT_SSE},
    {"mulss", CPU_FEAT_SSE},
    {"divss", CPU_FEAT_SSE},
    {"sqrtss", CPU_FEAT_SSE},
    {"minss", CPU_FEAT_SSE},
    {"maxss", CPU_FEAT_SSE},
    {"comiss", CPU_FEAT_SSE},
    {"ucomiss", CPU_FEAT_SSE},
    {"cvtss2si", CPU_FEAT_SSE},
    {"cvttss2si", CPU_FEAT_SSE},
    {"cvtsi2ss", CPU_FEAT_SSE},
    {"addps", CPU_FEAT_SSE},
    {"subps", CPU_FEAT_SSE},
    {"mulps", CPU_FEAT_SSE},
    {"divps", CPU_FEAT_SSE},
    {"sqrtps", CPU_FEAT_SSE},
    {"minps", CPU_FEAT_SSE},
    {"maxps", CPU_FEAT_SSE},
    {"unpcklps", CPU_FEAT_SSE},
    {"unpckhps", CPU_FEAT_SSE},
    {"andps", CPU_FEAT_SSE},
    {"andnps", CPU_FEAT_SSE},
    {"orps", CPU_FEAT_SSE},
    {"xorps", CPU_FEAT_SSE},
    {"movss", CPU_FEAT_SSE},
    {"movaps", CPU_FEAT_SSE},
    {"movups", CPU_FEAT_SSE},
    {"movmskps", CPU_FEAT_SSE},
    {"cmpps", CPU_FEAT_SSE},
    {"cmpss", CPU_FEAT_SSE},
    {"shufps", CPU_FEAT_SSE},
    {"movlps", CPU_FEAT_SSE},
    {"movhps", CPU_FEAT_SSE},
    {"movhlps", CPU_FEAT_SSE},
    {"movlhps", CPU_FEAT_SSE},
    {"prefetchnta", CPU_FEAT_SSE},
    {"prefetcht0", CPU_FEAT_SSE},
    {"prefetcht1", CPU_FEAT_SSE},
    {"prefetcht2", CPU_FEAT_SSE},
    {"addsd", CPU_FEAT_SSE2},
    {"subsd", CPU_FEAT_SSE2},
    {"mulsd", CPU_FEAT_SSE2},
    {"divsd", CPU_FEAT_SSE2},
    {"sqrtsd", CPU_FEAT_SSE2},
    {"minsd", CPU_FEAT_SSE2},
    {"maxsd", CPU_FEAT_SSE2},
    {"comisd", CPU_FEAT_SSE2},
    {"ucomisd", CPU_FEAT_SSE2},
    {"cvtsd2si", CPU_FEAT_SSE2},
    {"cvttsd2si", CPU_FEAT_SSE2},
    {"cvtsi2sd", CPU_FEAT_SSE2},
    {"addpd", CPU_FEAT_SSE2},
    {"subpd", CPU_FEAT_SSE2},
    {"mulpd", CPU_FEAT_SSE2},
    {"divpd", CPU_FEAT_SSE2},
    {"sqrtpd", CPU_FEAT_SSE2},
    {"minpd", CPU_FEAT_SSE2},
    {"maxpd", CPU_FEAT_SSE2},
    {"unpcklpd", CPU_FEAT_SSE2},
    {"unpckhpd", CPU_FEAT_SSE2},
    {"andpd", CPU_FEAT_SSE2},
    {"andnpd", CPU_FEAT_SSE2},
    {"orpd", CPU_FEAT_SSE2},
    {"xorpd", CPU_FEAT_SSE2},
    {"movsd", CPU_FEAT_SSE2},
    {"movapd", CPU_FEAT_SSE2},
    {"movupd", CPU_FEAT_SSE2},
    {"movmskpd", CPU_FEAT_SSE2},
    {"cmppd", CPU_FEAT_SSE2},
    {"cmpsd", CPU_FEAT_SSE2},
    {"shufpd", CPU_FEAT_SSE2},
    {"movlpd", CPU_FEAT_SSE2},
    {"movhpd", CPU_FEAT_SSE2},
    {"movntdq", CPU_FEAT_SSE2},
    {"movnti", CPU_FEAT_SSE2},
    {"maskmovdqu", CPU_FEAT_SSE2},
    {"lfence", CPU_FEAT_SSE2},
    {"mfence", CPU_FEAT_SSE2},
    {"sfence", CPU_FEAT_SSE2},
    {"pause", CPU_FEAT_SSE2},
    {"clflush", CPU_FEAT_SSE2},
    {"cvtss2sd", CPU_FEAT_SSE2},
    {"cvtsd2ss", CPU_FEAT_SSE2},
    {"cvtps2pd", CPU_FEAT_SSE2},
    {"cvtpd2ps", CPU_FEAT_SSE2},
    {"cvtdq2ps", CPU_FEAT_SSE2},
    {"cvtps2dq", CPU_FEAT_SSE2},
    {"cvttps2dq", CPU_FEAT_SSE2},
    {"cvtdq2pd", CPU_FEAT_SSE2},
    {"cvtpd2dq", CPU_FEAT_SSE2},
    {"cvttpd2dq", CPU_FEAT_SSE2},
    {"movdqa", CPU_FEAT_SSE2},
    {"movdqu", CPU_FEAT_SSE2},
    {"movd", CPU_FEAT_SSE2},
    {"movq", CPU_FEAT_SSE2},
    {"paddb", CPU_FEAT_SSE2},
    {"paddw", CPU_FEAT_SSE2},
    {"paddd", CPU_FEAT_SSE2},
    {"paddq", CPU_FEAT_SSE2},
    {"psubb", CPU_FEAT_SSE2},
    {"psubw", CPU_FEAT_SSE2},
    {"psubd", CPU_FEAT_SSE2},
    {"psubq", CPU_FEAT_SSE2},
    {"paddsb", CPU_FEAT_SSE2},
    {"paddsw", CPU_FEAT_SSE2},
    {"paddusb", CPU_FEAT_SSE2},
    {"paddusw", CPU_FEAT_SSE2},
    {"psubsb", CPU_FEAT_SSE2},
    {"psubsw", CPU_FEAT_SSE2},
    {"psubusb", CPU_FEAT_SSE2},
    {"psubusw", CPU_FEAT_SSE2},
    {"pmullw", CPU_FEAT_SSE2},
    {"pmulhw", CPU_FEAT_SSE2},
    {"pmulhuw", CPU_FEAT_SSE2},
    {"pmuludq", CPU_FEAT_SSE2},
    {"pmaddwd", CPU_FEAT_SSE2},
    {"psadbw", CPU_FEAT_SSE2},
    {"pavgb", CPU_FEAT_SSE2},
    {"pavgw", CPU_FEAT_SSE2},
    {"pminsw", CPU_FEAT_SSE2},
    {"pmaxsw", CPU_FEAT_SSE2},
    {"pminub", CPU_FEAT_SSE2},
    {"pmaxub", CPU_FEAT_SSE2},
    {"pand", CPU_FEAT_SSE2},
    {"pandn", CPU_FEAT_SSE2},
    {"por", CPU_FEAT_SSE2},
    {"pxor", CPU_FEAT_SSE2},
    {"pcmpeqb", CPU_FEAT_SSE2},
    {"pcmpeqw", CPU_FEAT_SSE2},
    {"pcmpeqd", CPU_FEAT_SSE2},
    {"pcmpgtb", CPU_FEAT_SSE2},
    {"pcmpgtw", CPU_FEAT_SSE2},
    {"pcmpgtd", CPU_FEAT_SSE2},
    {"punpcklbw", CPU_FEAT_SSE2},
    {"punpcklwd", CPU_FEAT_SSE2},
    {"punpckldq", CPU_FEAT_SSE2},
    {"punpcklqdq", CPU_FEAT_SSE2},
    {"punpckhbw", CPU_FEAT_SSE2},
    {"punpckhwd", CPU_FEAT_SSE2},
    {"punpckhdq", CPU_FEAT_SSE2},
    {"punpckhqdq", CPU_FEAT_SSE2},
    {"packsswb", CPU_FEAT_SSE2},
    {"packssdw", CPU_FEAT_SSE2},
    {"packuswb", CPU_FEAT_SSE2},
    {"psllw", CPU_FEAT_SSE2},
    {"pslld", CPU_FEAT_SSE2},
    {"psllq", CPU_FEAT_SSE2},
    {"psrlw", CPU_FEAT_SSE2},
    {"psrld", CPU_FEAT_SSE2},
    {"psrlq", CPU_FEAT_SSE2},
    {"psraw", CPU_FEAT_SSE2},
    {"psrad", CPU_FEAT_SSE2},
    {"pslldq", CPU_FEAT_SSE2},
    {"psrldq", CPU_FEAT_SSE2},
    {"pshufd", CPU_FEAT_SSE2},
    {"pshuflw", CPU_FEAT_SSE2},
    {"pshufhw", CPU_FEAT_SSE2},
    {"roundss", CPU_FEAT_SSE41},
    {"roundsd", CPU_FEAT_SSE41},
    {"cmpxchg8b", CPU_FEAT_CX8},
    {"cmpxchg16b", CPU_FEAT_CX16},
    {"rdtscp", CPU_FEAT_RDTSCP},
    {"xgetbv", CPU_FEAT_XSAVE},
    {"xsetbv", CPU_FEAT_XSAVE},
    {"popcnt", CPU_FEAT_POPCNT},
    {"lzcnt", CPU_FEAT_ABM},
    {"tzcnt", CPU_FEAT_BMI1},
    {"crc32", CPU_FEAT_SSE42},
    {"movbe", CPU_FEAT_MOVBE},
    {"rdrand", CPU_FEAT_RDRAND},
    {"rdseed", CPU_FEAT_RDSEED},
    {"rdpkru", CPU_FEAT_PKU},
    {"wrpkru", CPU_FEAT_PKU},
};

static char cpu_fold(char c) {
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
    case CPU_FEAT_CX8:
        return "CX8";
    case CPU_FEAT_CX16:
        return "CX16";
    case CPU_FEAT_SSE:
        return "SSE";
    case CPU_FEAT_SSE2:
        return "SSE2";
    case CPU_FEAT_SSE3:
        return "SSE3";
    case CPU_FEAT_SSSE3:
        return "SSSE3";
    case CPU_FEAT_SSE41:
        return "SSE4.1";
    case CPU_FEAT_SSE42:
        return "SSE4.2";
    case CPU_FEAT_RDTSCP:
        return "RDTSCP";
    case CPU_FEAT_POPCNT:
        return "POPCNT";
    case CPU_FEAT_MOVBE:
        return "MOVBE";
    case CPU_FEAT_ABM:
        return "ABM";
    case CPU_FEAT_AVX:
        return "AVX";
    case CPU_FEAT_XSAVE:
        return "XSAVE";
    case CPU_FEAT_RDRAND:
        return "RDRAND";
    case CPU_FEAT_BMI1:
        return "BMI1";
    case CPU_FEAT_AVX2:
        return "AVX2";
    case CPU_FEAT_RDSEED:
        return "RDSEED";
    case CPU_FEAT_PKU:
        return "PKU";
    case CPU_FEAT_AVX512F:
        return "AVX-512F";
    default:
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
