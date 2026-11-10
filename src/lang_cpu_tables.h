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

#define CPU_FEAT_I8086 (1ull << 0)
#define CPU_FEAT_I286 (1ull << 1)
#define CPU_FEAT_I386 (1ull << 2)
#define CPU_FEAT_I486 (1ull << 3)
#define CPU_FEAT_I586 (1ull << 4)
#define CPU_FEAT_I686 (1ull << 5)
#define CPU_FEAT_X8664 (1ull << 6)
#define CPU_FEAT_X87 (1ull << 7)
#define CPU_FEAT_MMX (1ull << 8)
#define CPU_FEAT_CX8 (1ull << 9)
#define CPU_FEAT_CX16 (1ull << 10)
#define CPU_FEAT_SSE (1ull << 11)
#define CPU_FEAT_SSE2 (1ull << 12)
#define CPU_FEAT_SSE3 (1ull << 13)
#define CPU_FEAT_SSSE3 (1ull << 14)
#define CPU_FEAT_SSE41 (1ull << 15)
#define CPU_FEAT_SSE42 (1ull << 16)
#define CPU_FEAT_RDTSCP (1ull << 17)
#define CPU_FEAT_POPCNT (1ull << 18)
#define CPU_FEAT_MOVBE (1ull << 19)
#define CPU_FEAT_ABM (1ull << 20)
#define CPU_FEAT_AVX (1ull << 21)
#define CPU_FEAT_XSAVE (1ull << 22)
#define CPU_FEAT_RDRAND (1ull << 23)
#define CPU_FEAT_BMI1 (1ull << 24)
#define CPU_FEAT_AVX2 (1ull << 25)
#define CPU_FEAT_AVX512F (1ull << 26)
#define CPU_FEAT_AMD3DNOW (1ull << 27)
#define CPU_FEAT_SSE4A (1ull << 28)
#define CPU_FEAT_FMA (1ull << 29)
#define CPU_FEAT_F16C (1ull << 30)
#define CPU_FEAT_BMI2 (1ull << 31)
#define CPU_FEAT_AES (1ull << 32)
#define CPU_FEAT_RDSEED (1ull << 33)
#define CPU_FEAT_PKU (1ull << 34)
#define CPU_FEAT_AVX512CD (1ull << 35)
#define CPU_FEAT_AVX512BW (1ull << 36)
#define CPU_FEAT_AVX512DQ (1ull << 37)
#define CPU_FEAT_AVX512VL (1ull << 38)
#define CPU_FEAT_AVX512ER (1ull << 39)
#define CPU_FEAT_AVX512PF (1ull << 40)

typedef struct {
    const char *name;
    CpuFeat     feat;
    unsigned    max_bits;
} CpuDef;

typedef struct {
    const char *mn;
    CpuFeat     feat;
} InsnCpuDef;

/* 处理器型号（含别名行）。查找时忽略大小写、'-'、'_' 与 '.'。 */
static const CpuDef CPU_DEFS[] = {
    {"8086", 0x0000000000000001ull, 16},
    {"8088", 0x0000000000000001ull, 16},
    {"80186", 0x0000000000000001ull, 16},
    {"i186", 0x0000000000000001ull, 16},
    {"80188", 0x0000000000000001ull, 16},
    {"i188", 0x0000000000000001ull, 16},
    {"80286", 0x0000000000000003ull, 16},
    {"286", 0x0000000000000003ull, 16},
    {"386dx", 0x0000000000000007ull, 32},
    {"80386", 0x0000000000000007ull, 32},
    {"386", 0x0000000000000007ull, 32},
    {"i386dx", 0x0000000000000007ull, 32},
    {"386sx", 0x0000000000000007ull, 32},
    {"i386sx", 0x0000000000000007ull, 32},
    {"486dx", 0x000000000000008Full, 32},
    {"80486", 0x000000000000008Full, 32},
    {"486", 0x000000000000008Full, 32},
    {"i486dx", 0x000000000000008Full, 32},
    {"486sx", 0x000000000000000Full, 32},
    {"i486sx", 0x000000000000000Full, 32},
    {"486dx2", 0x000000000000008Full, 32},
    {"i486dx2", 0x000000000000008Full, 32},
    {"486dx4", 0x000000000000008Full, 32},
    {"i486dx4", 0x000000000000008Full, 32},
    {"pentium", 0x00000000000002BFull, 32},
    {"p5", 0x00000000000002BFull, 32},
    {"pentium-pro", 0x00000000000002BFull, 32},
    {"p6", 0x00000000000002BFull, 32},
    {"pentium-mmx", 0x00000000000003BFull, 32},
    {"p5-mmx", 0x00000000000003BFull, 32},
    {"pentium2", 0x00000000000003BFull, 32},
    {"pii", 0x00000000000003BFull, 32},
    {"pentium3", 0x0000000000000FBFull, 32},
    {"piii", 0x0000000000000FBFull, 32},
    {"pentium4", 0x0000000000001FBFull, 32},
    {"p4", 0x0000000000001FBFull, 32},
    {"pentium-m", 0x0000000000001FBFull, 32},
    {"banias", 0x0000000000001FBFull, 32},
    {"prescott", 0x0000000000003FFFull, 64},
    {"pentium4-em64t", 0x0000000000003FFFull, 64},
    {"core", 0x0000000000007FFFull, 64},
    {"core2", 0x0000000000007FFFull, 64},
    {"penryn", 0x000000000000FFFFull, 64},
    {"nehalem", 0x000000000007FFFFull, 64},
    {"westmere", 0x000000000007FFFFull, 64},
    {"sandybridge", 0x00000000007FFFFFull, 64},
    {"ivybridge", 0x0000000000FFFFFFull, 64},
    {"haswell", 0x00000000E3FFFFFFull, 64},
    {"broadwell", 0x00000002E3FFFFFFull, 64},
    {"skylake", 0x00000002E3FFFFFFull, 64},
    {"kabylake", 0x00000002E3FFFFFFull, 64},
    {"coffeelake", 0x00000002E3FFFFFFull, 64},
    {"icelake", 0x0000007AE7FFFFFFull, 64},
    {"cometlake", 0x00000002E3FFFFFFull, 64},
    {"tigerlake", 0x0000007EE7FFFFFFull, 64},
    {"alderlake", 0x00000006E3FFFFFFull, 64},
    {"raptorlake", 0x00000006E3FFFFFFull, 64},
    {"skylake-avx512", 0x0000007EE7FFFFFFull, 64},
    {"avx512", 0x0000007EE7FFFFFFull, 64},
    {"cascadelake", 0x0000007EE7FFFFFFull, 64},
    {"sapphirerapids", 0x0000007EE7FFFFFFull, 64},
    {"am386", 0x0000000000000007ull, 32},
    {"am486", 0x000000000000008Full, 32},
    {"am5x86", 0x000000000000008Full, 32},
    {"k5", 0x000000000000009Full, 32},
    {"k6", 0x000000000000019Full, 32},
    {"k6-2", 0x000000000800019Full, 32},
    {"k6-3", 0x000000000800019Full, 32},
    {"athlon", 0x00000000080001BFull, 32},
    {"k7", 0x00000000080001BFull, 32},
    {"athlon-xp", 0x0000000008000FBFull, 32},
    {"k8", 0x0000000008001FFFull, 64},
    {"athlon64", 0x0000000008001FFFull, 64},
    {"k10", 0x0000000018003FFFull, 64},
    {"phenom", 0x0000000018003FFFull, 64},
    {"bulldozer", 0x00000001107FFFFFull, 64},
    {"fx", 0x00000001107FFFFFull, 64},
    {"piledriver", 0x0000000171FFFFFFull, 64},
    {"steamroller", 0x0000000171FFFFFFull, 64},
    {"excavator", 0x0000000171FFFFFFull, 64},
    {"zen", 0x00000003F3FFFFFFull, 64},
    {"zen2", 0x00000003F3FFFFFFull, 64},
    {"zen3", 0x00000003F3FFFFFFull, 64},
    {"zen4", 0x0000007BF7FFFFFFull, 64},
    {"x64", 0x0000000000001E7Full, 64},
    {"generic64", 0x0000000000001E7Full, 64},
    {"baseline", 0x0000000000001E7Full, 64},
};

/* 指令集级别：与处理器模式无关，max_bits 恒为 64。 */
static const CpuDef ISA_DEFS[] = {
    {"i8086", 0x0000000000000001ull, 64},
    {"i286", 0x0000000000000003ull, 64},
    {"i386", 0x0000000000000007ull, 64},
    {"i486", 0x000000000000000Full, 64},
    {"i586", 0x000000000000001Full, 64},
    {"i686", 0x000000000000003Full, 64},
    {"x86-64", 0x0000000000001E7Full, 64},
    {"x87", 0x0000000000000080ull, 64},
    {"mmx", 0x0000000000000100ull, 64},
    {"cx8", 0x000000000000023Full, 64},
    {"cx16", 0x000000000000063Full, 64},
    {"sse", 0x0000000000000E3Full, 64},
    {"sse2", 0x0000000000001E3Full, 64},
    {"sse3", 0x0000000000003E3Full, 64},
    {"ssse3", 0x0000000000007E3Full, 64},
    {"sse41", 0x000000000000FE3Full, 64},
    {"sse42", 0x000000000001FE3Full, 64},
    {"rdtscp", 0x000000000003FE3Full, 64},
    {"popcnt", 0x000000000007FE3Full, 64},
    {"movbe", 0x00000000000FFE3Full, 64},
    {"abm", 0x00000000001FFE3Full, 64},
    {"avx", 0x00000000003FFE3Full, 64},
    {"xsave", 0x00000000007FFE3Full, 64},
    {"rdrand", 0x0000000000FFFE3Full, 64},
    {"bmi1", 0x0000000001FFFE3Full, 64},
    {"avx2", 0x0000000003FFFE3Full, 64},
    {"avx512f", 0x0000000007FFFE3Full, 64},
    {"amd3dnow", 0x0000000008000100ull, 64},
    {"sse4a", 0x0000000010003E3Full, 64},
    {"fma", 0x00000000203FFE3Full, 64},
    {"f16c", 0x00000000403FFE3Full, 64},
    {"bmi2", 0x0000000081FFFE3Full, 64},
    {"aes", 0x000000010001FE3Full, 64},
    {"rdseed", 0x0000000203FFFE3Full, 64},
    {"pku", 0x0000000603FFFE3Full, 64},
    {"avx512cd", 0x0000000807FFFE3Full, 64},
    {"avx512bw", 0x0000001007FFFE3Full, 64},
    {"avx512dq", 0x0000002007FFFE3Full, 64},
    {"avx512vl", 0x0000004007FFFE3Full, 64},
    {"avx512er", 0x0000008007FFFE3Full, 64},
    {"avx512pf", 0x0000010007FFFE3Full, 64},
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
    {"addsubps", CPU_FEAT_SSE3},
    {"addsubpd", CPU_FEAT_SSE3},
    {"haddps", CPU_FEAT_SSE3},
    {"haddpd", CPU_FEAT_SSE3},
    {"hsubps", CPU_FEAT_SSE3},
    {"hsubpd", CPU_FEAT_SSE3},
    {"lddqu", CPU_FEAT_SSE3},
    {"movddup", CPU_FEAT_SSE3},
    {"movshdup", CPU_FEAT_SSE3},
    {"movsldup", CPU_FEAT_SSE3},
    {"fisttp", CPU_FEAT_SSE3},
    {"monitor", CPU_FEAT_SSE3},
    {"mwait", CPU_FEAT_SSE3},
    {"pshufb", CPU_FEAT_SSSE3},
    {"phaddw", CPU_FEAT_SSSE3},
    {"phaddd", CPU_FEAT_SSSE3},
    {"phaddsw", CPU_FEAT_SSSE3},
    {"pmaddubsw", CPU_FEAT_SSSE3},
    {"phsubw", CPU_FEAT_SSSE3},
    {"phsubd", CPU_FEAT_SSSE3},
    {"phsubsw", CPU_FEAT_SSSE3},
    {"psignb", CPU_FEAT_SSSE3},
    {"psignw", CPU_FEAT_SSSE3},
    {"psignd", CPU_FEAT_SSSE3},
    {"pmulhrsw", CPU_FEAT_SSSE3},
    {"pabsb", CPU_FEAT_SSSE3},
    {"pabsw", CPU_FEAT_SSSE3},
    {"pabsd", CPU_FEAT_SSSE3},
    {"palignr", CPU_FEAT_SSSE3},
    {"roundss", CPU_FEAT_SSE41},
    {"roundsd", CPU_FEAT_SSE41},
    {"roundps", CPU_FEAT_SSE41},
    {"roundpd", CPU_FEAT_SSE41},
    {"blendps", CPU_FEAT_SSE41},
    {"blendpd", CPU_FEAT_SSE41},
    {"blendvps", CPU_FEAT_SSE41},
    {"blendvpd", CPU_FEAT_SSE41},
    {"pblendvb", CPU_FEAT_SSE41},
    {"pblendw", CPU_FEAT_SSE41},
    {"dpps", CPU_FEAT_SSE41},
    {"dppd", CPU_FEAT_SSE41},
    {"extractps", CPU_FEAT_SSE41},
    {"insertps", CPU_FEAT_SSE41},
    {"movntdqa", CPU_FEAT_SSE41},
    {"mpsadbw", CPU_FEAT_SSE41},
    {"packusdw", CPU_FEAT_SSE41},
    {"pcmpeqq", CPU_FEAT_SSE41},
    {"pextrb", CPU_FEAT_SSE41},
    {"pextrd", CPU_FEAT_SSE41},
    {"pextrq", CPU_FEAT_SSE41},
    {"phminposuw", CPU_FEAT_SSE41},
    {"pinsrb", CPU_FEAT_SSE41},
    {"pinsrd", CPU_FEAT_SSE41},
    {"pinsrq", CPU_FEAT_SSE41},
    {"pmaxsb", CPU_FEAT_SSE41},
    {"pmaxsd", CPU_FEAT_SSE41},
    {"pmaxuw", CPU_FEAT_SSE41},
    {"pmaxud", CPU_FEAT_SSE41},
    {"pminsb", CPU_FEAT_SSE41},
    {"pminsd", CPU_FEAT_SSE41},
    {"pminuw", CPU_FEAT_SSE41},
    {"pminud", CPU_FEAT_SSE41},
    {"pmovsxbw", CPU_FEAT_SSE41},
    {"pmovsxbd", CPU_FEAT_SSE41},
    {"pmovsxbq", CPU_FEAT_SSE41},
    {"pmovsxwd", CPU_FEAT_SSE41},
    {"pmovsxwq", CPU_FEAT_SSE41},
    {"pmovsxdq", CPU_FEAT_SSE41},
    {"pmovzxbw", CPU_FEAT_SSE41},
    {"pmovzxbd", CPU_FEAT_SSE41},
    {"pmovzxbq", CPU_FEAT_SSE41},
    {"pmovzxwd", CPU_FEAT_SSE41},
    {"pmovzxwq", CPU_FEAT_SSE41},
    {"pmovzxdq", CPU_FEAT_SSE41},
    {"pmuldq", CPU_FEAT_SSE41},
    {"pmulld", CPU_FEAT_SSE41},
    {"ptest", CPU_FEAT_SSE41},
    {"pcmpestri", CPU_FEAT_SSE42},
    {"pcmpestrm", CPU_FEAT_SSE42},
    {"pcmpistri", CPU_FEAT_SSE42},
    {"pcmpistrm", CPU_FEAT_SSE42},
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
    case CPU_FEAT_I8086:
        return "8086";
    case CPU_FEAT_I286:
        return "i286";
    case CPU_FEAT_I386:
        return "i386";
    case CPU_FEAT_I486:
        return "i486";
    case CPU_FEAT_I586:
        return "Pentium";
    case CPU_FEAT_I686:
        return "P6";
    case CPU_FEAT_X8664:
        return "x86-64";
    case CPU_FEAT_X87:
        return "x87";
    case CPU_FEAT_MMX:
        return "MMX";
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
    case CPU_FEAT_AVX512F:
        return "AVX-512F";
    case CPU_FEAT_AMD3DNOW:
        return "3DNow!";
    case CPU_FEAT_SSE4A:
        return "SSE4a";
    case CPU_FEAT_FMA:
        return "FMA";
    case CPU_FEAT_F16C:
        return "F16C";
    case CPU_FEAT_BMI2:
        return "BMI2";
    case CPU_FEAT_AES:
        return "AES-NI";
    case CPU_FEAT_RDSEED:
        return "RDSEED";
    case CPU_FEAT_PKU:
        return "PKU";
    case CPU_FEAT_AVX512CD:
        return "AVX-512CD";
    case CPU_FEAT_AVX512BW:
        return "AVX-512BW";
    case CPU_FEAT_AVX512DQ:
        return "AVX-512DQ";
    case CPU_FEAT_AVX512VL:
        return "AVX-512VL";
    case CPU_FEAT_AVX512ER:
        return "AVX-512ER";
    case CPU_FEAT_AVX512PF:
        return "AVX-512PF";
    default:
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
