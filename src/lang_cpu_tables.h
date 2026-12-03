/* 自动生成文件，请勿手工编辑。
 * 生成器：tools/gen_cpu_tables.py（数据源：tools/cpus.dat、tools/regs.dat）
 * 重新生成：python tools/gen_cpu_tables.py
 *
 * [isa] 指令集词表与 [cpu] 型号表由 cpus.dat 提供，型号的能力掩码由
 * 扩展闭包展开。max_bits 小于 64 的型号在 64 位输出下会被 cpu 伪指令
 * 拒绝；data_bus/addr_bus 等参考字段只存在于数据文件，不参与判断。
 * 寄存器表（RegDef/REGS[]）由 regs.dat 提供。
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

#define CPU_FEAT_I8086 cpu_feat_bit(0)
#define CPU_FEAT_I286 cpu_feat_bit(1)
#define CPU_FEAT_I386 cpu_feat_bit(2)
#define CPU_FEAT_I486 cpu_feat_bit(3)
#define CPU_FEAT_I586 cpu_feat_bit(4)
#define CPU_FEAT_I686 cpu_feat_bit(5)
#define CPU_FEAT_X8664 cpu_feat_bit(6)
#define CPU_FEAT_X87 cpu_feat_bit(7)
#define CPU_FEAT_MMX cpu_feat_bit(8)
#define CPU_FEAT_CX8 cpu_feat_bit(9)
#define CPU_FEAT_CX16 cpu_feat_bit(10)
#define CPU_FEAT_SSE cpu_feat_bit(11)
#define CPU_FEAT_SSE2 cpu_feat_bit(12)
#define CPU_FEAT_SSE3 cpu_feat_bit(13)
#define CPU_FEAT_SSSE3 cpu_feat_bit(14)
#define CPU_FEAT_SSE41 cpu_feat_bit(15)
#define CPU_FEAT_SSE42 cpu_feat_bit(16)
#define CPU_FEAT_RDTSCP cpu_feat_bit(17)
#define CPU_FEAT_POPCNT cpu_feat_bit(18)
#define CPU_FEAT_MOVBE cpu_feat_bit(19)
#define CPU_FEAT_ABM cpu_feat_bit(20)
#define CPU_FEAT_AVX cpu_feat_bit(21)
#define CPU_FEAT_XSAVE cpu_feat_bit(22)
#define CPU_FEAT_RDRAND cpu_feat_bit(23)
#define CPU_FEAT_BMI1 cpu_feat_bit(24)
#define CPU_FEAT_AVX2 cpu_feat_bit(25)
#define CPU_FEAT_AVX512F cpu_feat_bit(26)
#define CPU_FEAT_AMD3DNOW cpu_feat_bit(27)
#define CPU_FEAT_SSE4A cpu_feat_bit(28)
#define CPU_FEAT_FMA cpu_feat_bit(29)
#define CPU_FEAT_FMA4 cpu_feat_bit(30)
#define CPU_FEAT_F16C cpu_feat_bit(31)
#define CPU_FEAT_BMI2 cpu_feat_bit(32)
#define CPU_FEAT_AES cpu_feat_bit(33)
#define CPU_FEAT_RDSEED cpu_feat_bit(34)
#define CPU_FEAT_PKU cpu_feat_bit(35)
#define CPU_FEAT_AVX512CD cpu_feat_bit(36)
#define CPU_FEAT_AVX512BW cpu_feat_bit(37)
#define CPU_FEAT_AVX512DQ cpu_feat_bit(38)
#define CPU_FEAT_AVX512VL cpu_feat_bit(39)
#define CPU_FEAT_AVX512ER cpu_feat_bit(40)
#define CPU_FEAT_AVX512PF cpu_feat_bit(41)
#define CPU_FEAT_VAES cpu_feat_bit(42)
#define CPU_FEAT_I80186 cpu_feat_bit(43)
#define CPU_FEAT_PCLMUL cpu_feat_bit(44)
#define CPU_FEAT_SHA cpu_feat_bit(45)
#define CPU_FEAT_ADX cpu_feat_bit(46)
#define CPU_FEAT_FSGSBASE cpu_feat_bit(47)
#define CPU_FEAT_VMX cpu_feat_bit(48)
#define CPU_FEAT_CET cpu_feat_bit(49)
#define CPU_FEAT_FXSR cpu_feat_bit(50)
#define CPU_FEAT_AVX512IFMA cpu_feat_bit(51)
#define CPU_FEAT_AVX512VBMI cpu_feat_bit(52)
#define CPU_FEAT_AVX512VP2INTERSECT cpu_feat_bit(53)
#define CPU_FEAT_PREFETCHW cpu_feat_bit(54)
#define CPU_FEAT_PREFETCHWT1 cpu_feat_bit(55)
#define CPU_FEAT_GFNI cpu_feat_bit(56)
#define CPU_FEAT_VPCLMULQDQ cpu_feat_bit(57)
#define CPU_FEAT_RDPID cpu_feat_bit(58)
#define CPU_FEAT_CLDEMOTE cpu_feat_bit(59)
#define CPU_FEAT_MOVDIR cpu_feat_bit(60)
#define CPU_FEAT_PTWRITE cpu_feat_bit(61)
#define CPU_FEAT_UINTR cpu_feat_bit(62)
#define CPU_FEAT_WAITPKG cpu_feat_bit(63)
#define CPU_FEAT_LKGS cpu_feat_bit(64)
#define CPU_FEAT_AVX512VBMI2 cpu_feat_bit(65)
#define CPU_FEAT_AVX512BITALG cpu_feat_bit(66)
#define CPU_FEAT_AVX512VPOPCNTDQ cpu_feat_bit(67)
#define CPU_FEAT_AVX512VNNI cpu_feat_bit(68)
#define CPU_FEAT_ENQCMD cpu_feat_bit(69)
#define CPU_FEAT_AVX512FP16 cpu_feat_bit(70)
#define CPU_FEAT_AVX512BF16 cpu_feat_bit(71)
#define CPU_FEAT_AVX101 cpu_feat_bit(72)
#define CPU_FEAT_AVX102 cpu_feat_bit(73)
#define CPU_FEAT_AVXNECONVERT cpu_feat_bit(74)
#define CPU_FEAT_AVX10VNNIINT8 cpu_feat_bit(75)
#define CPU_FEAT_AVX10VNNIINT16 cpu_feat_bit(76)
#define CPU_FEAT_PREFETCHI cpu_feat_bit(77)
#define CPU_FEAT_MOVRS cpu_feat_bit(78)
#define CPU_FEAT_AVXVNNI cpu_feat_bit(79)
#define CPU_FEAT_AVXVNNIINT8 cpu_feat_bit(80)
#define CPU_FEAT_AVXVNNIINT16 cpu_feat_bit(81)
#define CPU_FEAT_TBM cpu_feat_bit(82)
#define CPU_FEAT_LWP cpu_feat_bit(83)
#define CPU_FEAT_XOP cpu_feat_bit(84)
#define CPU_FEAT_KL cpu_feat_bit(85)
#define CPU_FEAT_AESKLE cpu_feat_bit(86)
#define CPU_FEAT_WIDEKL cpu_feat_bit(87)
#define CPU_FEAT_AMXTILE cpu_feat_bit(88)
#define CPU_FEAT_AMXINT8 cpu_feat_bit(89)
#define CPU_FEAT_AMXBF16 cpu_feat_bit(90)
#define CPU_FEAT_AMXFP16 cpu_feat_bit(91)
#define CPU_FEAT_AMXFP8 cpu_feat_bit(92)
#define CPU_FEAT_AMXTRANSPOSE cpu_feat_bit(93)
#define CPU_FEAT_AMXMOVRS cpu_feat_bit(94)
#define CPU_FEAT_AMXCOMPLEX cpu_feat_bit(95)
#define CPU_FEAT_AMXTF32 cpu_feat_bit(96)
#define CPU_FEAT_AMXAVX512 cpu_feat_bit(97)
#define CPU_FEAT_SHA512 cpu_feat_bit(98)
#define CPU_FEAT_SM3 cpu_feat_bit(99)
#define CPU_FEAT_SM4 cpu_feat_bit(100)
#define CPU_FEAT_RAOINT cpu_feat_bit(101)
#define CPU_FEAT_AVX512BMM cpu_feat_bit(102)
#define CPU_FEAT_APX cpu_feat_bit(103)
#define CPU_FEAT_AVX5124FMAPS cpu_feat_bit(104)
#define CPU_FEAT_AVX5124VNNIW cpu_feat_bit(105)
#define CPU_FEAT_INVPCID cpu_feat_bit(106)
#define CPU_FEAT_SERIALIZE cpu_feat_bit(107)
#define CPU_FEAT_WBNOINVD cpu_feat_bit(108)
#define CPU_FEAT_SVM cpu_feat_bit(109)
#define CPU_FEAT_SGX cpu_feat_bit(110)
#define CPU_FEAT_SEV cpu_feat_bit(111)
#define CPU_FEAT_CLZERO cpu_feat_bit(112)
#define CPU_FEAT_MONITORX cpu_feat_bit(113)
#define CPU_FEAT_RDPRU cpu_feat_bit(114)

typedef struct {
    const char *name;
    CpuFeat     feat;
    unsigned    max_bits;
} CpuDef;

/* 处理器型号（含别名行）。查找时忽略大小写、'-'、'_' 与 '.'。 */
static const CpuDef CPU_DEFS[] = {
    {"8086", {{0x0000000000000001ull, 0x0000000000000000ull}}, 16},
    {"8088", {{0x0000000000000001ull, 0x0000000000000000ull}}, 16},
    {"80186", {{0x0000080000000001ull, 0x0000000000000000ull}}, 16},
    {"i186", {{0x0000080000000001ull, 0x0000000000000000ull}}, 16},
    {"80188", {{0x0000080000000001ull, 0x0000000000000000ull}}, 16},
    {"i188", {{0x0000080000000001ull, 0x0000000000000000ull}}, 16},
    {"80286", {{0x0000080000000003ull, 0x0000000000000000ull}}, 16},
    {"286", {{0x0000080000000003ull, 0x0000000000000000ull}}, 16},
    {"386dx", {{0x0000080000000007ull, 0x0000000000000000ull}}, 32},
    {"80386", {{0x0000080000000007ull, 0x0000000000000000ull}}, 32},
    {"386", {{0x0000080000000007ull, 0x0000000000000000ull}}, 32},
    {"i386dx", {{0x0000080000000007ull, 0x0000000000000000ull}}, 32},
    {"386sx", {{0x0000080000000007ull, 0x0000000000000000ull}}, 32},
    {"i386sx", {{0x0000080000000007ull, 0x0000000000000000ull}}, 32},
    {"486dx", {{0x000008000000008Full, 0x0000000000000000ull}}, 32},
    {"80486", {{0x000008000000008Full, 0x0000000000000000ull}}, 32},
    {"486", {{0x000008000000008Full, 0x0000000000000000ull}}, 32},
    {"i486dx", {{0x000008000000008Full, 0x0000000000000000ull}}, 32},
    {"486sx", {{0x000008000000000Full, 0x0000000000000000ull}}, 32},
    {"i486sx", {{0x000008000000000Full, 0x0000000000000000ull}}, 32},
    {"486dx2", {{0x000008000000008Full, 0x0000000000000000ull}}, 32},
    {"i486dx2", {{0x000008000000008Full, 0x0000000000000000ull}}, 32},
    {"486dx4", {{0x000008000000008Full, 0x0000000000000000ull}}, 32},
    {"i486dx4", {{0x000008000000008Full, 0x0000000000000000ull}}, 32},
    {"pentium", {{0x00000800000002BFull, 0x0000000000000000ull}}, 32},
    {"p5", {{0x00000800000002BFull, 0x0000000000000000ull}}, 32},
    {"pentium-pro", {{0x00000800000002BFull, 0x0000000000000000ull}}, 32},
    {"p6", {{0x00000800000002BFull, 0x0000000000000000ull}}, 32},
    {"pentium-mmx", {{0x00000800000003BFull, 0x0000000000000000ull}}, 32},
    {"p5-mmx", {{0x00000800000003BFull, 0x0000000000000000ull}}, 32},
    {"pentium2", {{0x0004080000000FBFull, 0x0000000000000000ull}}, 32},
    {"pii", {{0x0004080000000FBFull, 0x0000000000000000ull}}, 32},
    {"pentium3", {{0x0000080000000FBFull, 0x0000000000000000ull}}, 32},
    {"piii", {{0x0000080000000FBFull, 0x0000000000000000ull}}, 32},
    {"pentium4", {{0x0000080000001FBFull, 0x0000000000000000ull}}, 32},
    {"p4", {{0x0000080000001FBFull, 0x0000000000000000ull}}, 32},
    {"pentium-m", {{0x0000080000001FBFull, 0x0000000000000000ull}}, 32},
    {"banias", {{0x0000080000001FBFull, 0x0000000000000000ull}}, 32},
    {"prescott", {{0x0000080000003FFFull, 0x0000000000000000ull}}, 64},
    {"pentium4-em64t", {{0x0000080000003FFFull, 0x0000000000000000ull}}, 64},
    {"core", {{0x0000080000007FFFull, 0x0000000000000000ull}}, 64},
    {"core2", {{0x0000080000007FFFull, 0x0000000000000000ull}}, 64},
    {"penryn", {{0x000008000000FFFFull, 0x0000000000000000ull}}, 64},
    {"nehalem", {{0x000008000007FFFFull, 0x0000000000000000ull}}, 64},
    {"westmere", {{0x000008020007FFFFull, 0x0000000000000000ull}}, 64},
    {"sandybridge", {{0x00000802007FFFFFull, 0x0000000000000000ull}}, 64},
    {"ivybridge", {{0x0000080200FFFFFFull, 0x0000000000000000ull}}, 64},
    {"haswell", {{0x00001803A3FFFFFFull, 0x0000000000000000ull}}, 64},
    {"broadwell", {{0x00405807A3FFFFFFull, 0x0000000000000000ull}}, 64},
    {"skylake", {{0x00405807A3FFFFFFull, 0x0000000000000000ull}}, 64},
    {"kabylake", {{0x00400807A3FFFFFFull, 0x0000000000000000ull}}, 64},
    {"coffeelake", {{0x00400807A3FFFFFFull, 0x0000000000000000ull}}, 64},
    {"icelake", {{0x03781CF7A7FFFFFFull, 0x000000000000001Eull}}, 64},
    {"cometlake", {{0x00400807A3FFFFFFull, 0x0000000000000000ull}}, 64},
    {"tigerlake", {{0x03781CFFA7FFFFFFull, 0x0000000000E00000ull}}, 64},
    {"alderlake", {{0x01400C0FA3FFFFFFull, 0x0000000000E08000ull}}, 64},
    {"raptorlake", {{0x01400C0FA3FFFFFFull, 0x0000000000E08000ull}}, 64},
    {"skylake-avx512", {{0x004058FFA7FFFFFFull, 0x0000000000000000ull}}, 64},
    {"avx512", {{0x004058FFA7FFFFFFull, 0x0000000000000000ull}}, 64},
    {"cascadelake", {{0x004058FFA7FFFFFFull, 0x0000000000000000ull}}, 64},
    {"sapphirerapids", {{0x03781CFFA7FFFFFFull, 0x00000000070084DEull}}, 64},
    {"knl", {{0x00C00B1007FFFFFFull, 0x0000000000000000ull}}, 64},
    {"xeon-phi-x200", {{0x00C00B1007FFFFFFull, 0x0000000000000000ull}}, 64},
    {"am386", {{0x0000080000000007ull, 0x0000000000000000ull}}, 32},
    {"am486", {{0x000008000000008Full, 0x0000000000000000ull}}, 32},
    {"am5x86", {{0x000008000000008Full, 0x0000000000000000ull}}, 32},
    {"k5", {{0x000008000000009Full, 0x0000000000000000ull}}, 32},
    {"k6", {{0x000008000000019Full, 0x0000000000000000ull}}, 32},
    {"k6-2", {{0x004008000800019Full, 0x0000000000000000ull}}, 32},
    {"k6-3", {{0x004008000800019Full, 0x0000000000000000ull}}, 32},
    {"athlon", {{0x0044080008000FBFull, 0x0000000000000000ull}}, 32},
    {"k7", {{0x0044080008000FBFull, 0x0000000000000000ull}}, 32},
    {"athlon-xp", {{0x0040080008000FBFull, 0x0000000000000000ull}}, 32},
    {"k8", {{0x0040080008001FFFull, 0x0000000000000000ull}}, 64},
    {"athlon64", {{0x0040080008001FFFull, 0x0000000000000000ull}}, 64},
    {"k10", {{0x0040080018003FFFull, 0x0000000000000000ull}}, 64},
    {"phenom", {{0x0040080018003FFFull, 0x0000000000000000ull}}, 64},
    {"bulldozer", {{0x00400802507FFFFFull, 0x00000000001C0000ull}}, 64},
    {"fx", {{0x00400802507FFFFFull, 0x00000000001C0000ull}}, 64},
    {"piledriver", {{0x00400802F1FFFFFFull, 0x00000000001C0000ull}}, 64},
    {"steamroller", {{0x00400802F1FFFFFFull, 0x00000000001C0000ull}}, 64},
    {"excavator", {{0x00400802F1FFFFFFull, 0x00000000001C0000ull}}, 64},
    {"zen", {{0x00400807B3FFFFFFull, 0x0000000000000000ull}}, 64},
    {"zen2", {{0x00400807B3FFFFFFull, 0x0000000000000000ull}}, 64},
    {"zen3", {{0x00400C07B3FFFFFFull, 0x0000000000000000ull}}, 64},
    {"zen4", {{0x03787CF7B7FFFFFFull, 0x000000000000809Eull}}, 64},
    {"x64", {{0x0000080000001E7Full, 0x0000000000000000ull}}, 64},
    {"generic64", {{0x0000080000001E7Full, 0x0000000000000000ull}}, 64},
    {"baseline", {{0x0000080000001E7Full, 0x0000000000000000ull}}, 64},
};

/* 指令集级别：与处理器模式无关，max_bits 恒为 64。 */
static const CpuDef ISA_DEFS[] = {
    {"i8086", {{0x0000000000000001ull, 0x0000000000000000ull}}, 64},
    {"i286", {{0x0000080000000003ull, 0x0000000000000000ull}}, 64},
    {"i386", {{0x0000080000000007ull, 0x0000000000000000ull}}, 64},
    {"i486", {{0x000008000000000Full, 0x0000000000000000ull}}, 64},
    {"i586", {{0x000008000000001Full, 0x0000000000000000ull}}, 64},
    {"i686", {{0x000008000000003Full, 0x0000000000000000ull}}, 64},
    {"x86-64", {{0x0000080000001E7Full, 0x0000000000000000ull}}, 64},
    {"x87", {{0x0000000000000080ull, 0x0000000000000000ull}}, 64},
    {"mmx", {{0x0000000000000100ull, 0x0000000000000000ull}}, 64},
    {"cx8", {{0x000008000000023Full, 0x0000000000000000ull}}, 64},
    {"cx16", {{0x000008000000063Full, 0x0000000000000000ull}}, 64},
    {"sse", {{0x0000080000000E3Full, 0x0000000000000000ull}}, 64},
    {"sse2", {{0x0000080000001E3Full, 0x0000000000000000ull}}, 64},
    {"sse3", {{0x0000080000003E3Full, 0x0000000000000000ull}}, 64},
    {"ssse3", {{0x0000080000007E3Full, 0x0000000000000000ull}}, 64},
    {"sse41", {{0x000008000000FE3Full, 0x0000000000000000ull}}, 64},
    {"sse42", {{0x000008000001FE3Full, 0x0000000000000000ull}}, 64},
    {"rdtscp", {{0x000008000003FE3Full, 0x0000000000000000ull}}, 64},
    {"popcnt", {{0x000008000007FE3Full, 0x0000000000000000ull}}, 64},
    {"movbe", {{0x00000800000FFE3Full, 0x0000000000000000ull}}, 64},
    {"abm", {{0x00000800001FFE3Full, 0x0000000000000000ull}}, 64},
    {"avx", {{0x00000800003FFE3Full, 0x0000000000000000ull}}, 64},
    {"xsave", {{0x00000800007FFE3Full, 0x0000000000000000ull}}, 64},
    {"rdrand", {{0x0000080000FFFE3Full, 0x0000000000000000ull}}, 64},
    {"bmi1", {{0x0000080001FFFE3Full, 0x0000000000000000ull}}, 64},
    {"avx2", {{0x0000080003FFFE3Full, 0x0000000000000000ull}}, 64},
    {"avx512f", {{0x0000080007FFFE3Full, 0x0000000000000000ull}}, 64},
    {"amd3dnow", {{0x0000000008000100ull, 0x0000000000000000ull}}, 64},
    {"sse4a", {{0x0000080010003E3Full, 0x0000000000000000ull}}, 64},
    {"fma", {{0x00000800203FFE3Full, 0x0000000000000000ull}}, 64},
    {"fma4", {{0x00000800403FFE3Full, 0x0000000000000000ull}}, 64},
    {"f16c", {{0x00000800803FFE3Full, 0x0000000000000000ull}}, 64},
    {"bmi2", {{0x0000080101FFFE3Full, 0x0000000000000000ull}}, 64},
    {"aes", {{0x000008020001FE3Full, 0x0000000000000000ull}}, 64},
    {"rdseed", {{0x0000080403FFFE3Full, 0x0000000000000000ull}}, 64},
    {"pku", {{0x0000080C03FFFE3Full, 0x0000000000000000ull}}, 64},
    {"avx512cd", {{0x0000081007FFFE3Full, 0x0000000000000000ull}}, 64},
    {"avx512bw", {{0x0000082007FFFE3Full, 0x0000000000000000ull}}, 64},
    {"avx512dq", {{0x0000084007FFFE3Full, 0x0000000000000000ull}}, 64},
    {"avx512vl", {{0x0000088007FFFE3Full, 0x0000000000000000ull}}, 64},
    {"avx512er", {{0x0000090007FFFE3Full, 0x0000000000000000ull}}, 64},
    {"avx512pf", {{0x00000A0007FFFE3Full, 0x0000000000000000ull}}, 64},
    {"vaes", {{0x00000C02003FFE3Full, 0x0000000000000000ull}}, 64},
    {"i80186", {{0x0000080000000001ull, 0x0000000000000000ull}}, 64},
    {"pclmul", {{0x000018020001FE3Full, 0x0000000000000000ull}}, 64},
    {"sha", {{0x000028020001FE3Full, 0x0000000000000000ull}}, 64},
    {"adx", {{0x0000480001FFFE3Full, 0x0000000000000000ull}}, 64},
    {"fsgsbase", {{0x0000880000001E7Full, 0x0000000000000000ull}}, 64},
    {"vmx", {{0x0001080000001E7Full, 0x0000000000000000ull}}, 64},
    {"cet", {{0x0002080000001E7Full, 0x0000000000000000ull}}, 64},
    {"fxsr", {{0x0004080000000E3Full, 0x0000000000000000ull}}, 64},
    {"avx512ifma", {{0x0008080007FFFE3Full, 0x0000000000000000ull}}, 64},
    {"avx512vbmi", {{0x0010082007FFFE3Full, 0x0000000000000000ull}}, 64},
    {"avx512vp2intersect", {{0x0020080007FFFE3Full, 0x0000000000000000ull}}, 64},
    {"prefetchw", {{0x0040000000000000ull, 0x0000000000000000ull}}, 64},
    {"prefetchwt1", {{0x0080080007FFFE3Full, 0x0000000000000000ull}}, 64},
    {"gfni", {{0x01000800003FFE3Full, 0x0000000000000000ull}}, 64},
    {"vpclmulqdq", {{0x02001802003FFE3Full, 0x0000000000000000ull}}, 64},
    {"rdpid", {{0x0400000000000000ull, 0x0000000000000000ull}}, 64},
    {"cldemote", {{0x0800000000000000ull, 0x0000000000000000ull}}, 64},
    {"movdir", {{0x1000000000000000ull, 0x0000000000000000ull}}, 64},
    {"ptwrite", {{0x2000000000000000ull, 0x0000000000000000ull}}, 64},
    {"uintr", {{0x4000000000000000ull, 0x0000000000000000ull}}, 64},
    {"waitpkg", {{0x8000000000000000ull, 0x0000000000000000ull}}, 64},
    {"lkgs", {{0x0000000000000000ull, 0x0000000000000001ull}}, 64},
    {"avx512vbmi2", {{0x0000082007FFFE3Full, 0x0000000000000002ull}}, 64},
    {"avx512bitalg", {{0x0000082007FFFE3Full, 0x0000000000000004ull}}, 64},
    {"avx512vpopcntdq", {{0x0000080007FFFE3Full, 0x0000000000000008ull}}, 64},
    {"avx512vnni", {{0x0000080007FFFE3Full, 0x0000000000000010ull}}, 64},
    {"enqcmd", {{0x0000000000000000ull, 0x0000000000000020ull}}, 64},
    {"avx512fp16", {{0x0000082007FFFE3Full, 0x0000000000000040ull}}, 64},
    {"avx512bf16", {{0x0000080007FFFE3Full, 0x0000000000000080ull}}, 64},
    {"avx10-1", {{0x0000088007FFFE3Full, 0x0000000000000100ull}}, 64},
    {"avx10-2", {{0x0000088007FFFE3Full, 0x0000000000000300ull}}, 64},
    {"avxneconvert", {{0x00000800003FFE3Full, 0x0000000000000400ull}}, 64},
    {"avx10vnniint8", {{0x0000088007FFFE3Full, 0x0000000000000B00ull}}, 64},
    {"avx10vnniint16", {{0x0000088007FFFE3Full, 0x0000000000001300ull}}, 64},
    {"prefetchi", {{0x0000000000000000ull, 0x0000000000002000ull}}, 64},
    {"movrs", {{0x0000000000000000ull, 0x0000000000004000ull}}, 64},
    {"avxvnni", {{0x00000800003FFE3Full, 0x0000000000008000ull}}, 64},
    {"avxvnniint8", {{0x00000800003FFE3Full, 0x0000000000010000ull}}, 64},
    {"avxvnniint16", {{0x00000800003FFE3Full, 0x0000000000020000ull}}, 64},
    {"tbm", {{0x0000000000000000ull, 0x0000000000040000ull}}, 64},
    {"lwp", {{0x0000000000000000ull, 0x0000000000080000ull}}, 64},
    {"xop", {{0x0000000000000000ull, 0x0000000000100000ull}}, 64},
    {"kl", {{0x0000000000000000ull, 0x0000000000200000ull}}, 64},
    {"aeskle", {{0x0000000000000000ull, 0x0000000000600000ull}}, 64},
    {"widekl", {{0x0000000000000000ull, 0x0000000000E00000ull}}, 64},
    {"amx-tile", {{0x0000000000000000ull, 0x0000000001000000ull}}, 64},
    {"amx-int8", {{0x0000000000000000ull, 0x0000000003000000ull}}, 64},
    {"amx-bf16", {{0x0000000000000000ull, 0x0000000005000000ull}}, 64},
    {"amx-fp16", {{0x0000000000000000ull, 0x0000000009000000ull}}, 64},
    {"amx-fp8", {{0x0000000000000000ull, 0x0000000011000000ull}}, 64},
    {"amx-transpose", {{0x0000000000000000ull, 0x0000000021000000ull}}, 64},
    {"amx-movrs", {{0x0000000000000000ull, 0x0000000041000000ull}}, 64},
    {"amx-complex", {{0x0000000000000000ull, 0x0000000081000000ull}}, 64},
    {"amx-tf32", {{0x0000000000000000ull, 0x0000000101000000ull}}, 64},
    {"amx-avx512", {{0x0000080007FFFE3Full, 0x0000000201000000ull}}, 64},
    {"sha512", {{0x00000800003FFE3Full, 0x0000000400000000ull}}, 64},
    {"sm3", {{0x00000800003FFE3Full, 0x0000000800000000ull}}, 64},
    {"sm4", {{0x00000800003FFE3Full, 0x0000001000000000ull}}, 64},
    {"rao-int", {{0x000008000000003Full, 0x0000002000000000ull}}, 64},
    {"avx512bmm", {{0x0000088007FFFE3Full, 0x0000004000000000ull}}, 64},
    {"apx", {{0x0000080000001E7Full, 0x0000008000000000ull}}, 64},
    {"avx5124fmaps", {{0x0000080007FFFE3Full, 0x0000010000000000ull}}, 64},
    {"avx5124vnniw", {{0x0000080007FFFE3Full, 0x0000020000000000ull}}, 64},
    {"invpcid", {{0x0000080000001E7Full, 0x0000040000000000ull}}, 64},
    {"serialize", {{0x0000080000001E7Full, 0x0000080000000000ull}}, 64},
    {"wbnoinvd", {{0x0000080000001E7Full, 0x0000100000000000ull}}, 64},
    {"svm", {{0x0000080000001E7Full, 0x0000200000000000ull}}, 64},
    {"sgx", {{0x0000080000001E7Full, 0x0000400000000000ull}}, 64},
    {"sev", {{0x0000080000001E7Full, 0x0000A00000000000ull}}, 64},
    {"clzero", {{0x0000080000001E7Full, 0x0001000000000000ull}}, 64},
    {"monitorx", {{0x0000080000001E7Full, 0x0002000000000000ull}}, 64},
    {"rdpru", {{0x0000080000001E7Full, 0x0004000000000000ull}}, 64},
};

typedef struct {
    const char *name;
    int         code;      /* 0..31（16..31 仅 EVEX 编码可用） */
    int         width;     /* 字节数：1/2/4/8 通用；16/32/64 向量；0 特殊（掩码/MMX） */
    bool        high8;     /* ah/ch/dh/bh：不允许 REX */
    bool        force_rex; /* spl/bpl/sil/dil：必须带 REX */
    bool        mmx;       /* mm0-mm7：宽度 0 的 MMX 寄存器，与 k 区分 */
    bool        sreg;      /* es/cs/ss/ds/fs/gs：宽度 2 的段寄存器，编码域独立 */
    bool        creg;      /* cr0/cr2-cr4/cr8：宽度 0 的控制寄存器，编码在 ModRM.reg */
    bool        dreg;      /* dr0-dr7：宽度 0 的调试寄存器 */
    bool        treg;      /* tr3-tr7：宽度 0 的测试寄存器 */
    bool        tmm;       /* tmm0-tmm7：宽度 0 的 tile 寄存器（AMX），与 k/mm 区分 */
    CpuFeat     cpu;       /* 最低可用的能力位（fs/gs = CPU_FEAT_I386）；0 = 无要求 */
} RegDef;

/* 寄存器表（数据源：tools/regs.dat），按声明顺序排列；
 * 按名字查找走 REG_NAME_ORDER 的二分（ADR-0029），不扫描本表。 */
static const RegDef REGS[] = {
    {"rax", 0, 8, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"rcx", 1, 8, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"rdx", 2, 8, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"rbx", 3, 8, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"rsp", 4, 8, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"rbp", 5, 8, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"rsi", 6, 8, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"rdi", 7, 8, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"r8", 8, 8, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"r9", 9, 8, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"r10", 10, 8, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"r11", 11, 8, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"r12", 12, 8, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"r13", 13, 8, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"r14", 14, 8, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"r15", 15, 8, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"r16", 16, 8, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"r17", 17, 8, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"r18", 18, 8, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"r19", 19, 8, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"r20", 20, 8, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"r21", 21, 8, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"r22", 22, 8, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"r23", 23, 8, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"r24", 24, 8, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"r25", 25, 8, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"r26", 26, 8, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"r27", 27, 8, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"r28", 28, 8, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"r29", 29, 8, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"r30", 30, 8, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"r31", 31, 8, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"r16d", 16, 4, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"r17d", 17, 4, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"r18d", 18, 4, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"r19d", 19, 4, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"r20d", 20, 4, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"r21d", 21, 4, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"r22d", 22, 4, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"r23d", 23, 4, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"r24d", 24, 4, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"r25d", 25, 4, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"r26d", 26, 4, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"r27d", 27, 4, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"r28d", 28, 4, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"r29d", 29, 4, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"r30d", 30, 4, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"r31d", 31, 4, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"r16w", 16, 2, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"r17w", 17, 2, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"r18w", 18, 2, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"r19w", 19, 2, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"r20w", 20, 2, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"r21w", 21, 2, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"r22w", 22, 2, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"r23w", 23, 2, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"r24w", 24, 2, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"r25w", 25, 2, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"r26w", 26, 2, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"r27w", 27, 2, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"r28w", 28, 2, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"r29w", 29, 2, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"r30w", 30, 2, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"r31w", 31, 2, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"r16b", 16, 1, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"r17b", 17, 1, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"r18b", 18, 1, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"r19b", 19, 1, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"r20b", 20, 1, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"r21b", 21, 1, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"r22b", 22, 1, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"r23b", 23, 1, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"r24b", 24, 1, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"r25b", 25, 1, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"r26b", 26, 1, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"r27b", 27, 1, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"r28b", 28, 1, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"r29b", 29, 1, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"r30b", 30, 1, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"r31b", 31, 1, false, false, false, false, false, false, false, false, {{0x0000000000000000ull, 0x0000008000000000ull}}},
    {"eax", 0, 4, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"ecx", 1, 4, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"edx", 2, 4, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"ebx", 3, 4, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"esp", 4, 4, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"ebp", 5, 4, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"esi", 6, 4, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"edi", 7, 4, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"r8d", 8, 4, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"r9d", 9, 4, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"r10d", 10, 4, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"r11d", 11, 4, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"r12d", 12, 4, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"r13d", 13, 4, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"r14d", 14, 4, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"r15d", 15, 4, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"ax", 0, 2, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"cx", 1, 2, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"dx", 2, 2, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"bx", 3, 2, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"sp", 4, 2, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"bp", 5, 2, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"si", 6, 2, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"di", 7, 2, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"r8w", 8, 2, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"r9w", 9, 2, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"r10w", 10, 2, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"r11w", 11, 2, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"r12w", 12, 2, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"r13w", 13, 2, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"r14w", 14, 2, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"r15w", 15, 2, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"al", 0, 1, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"cl", 1, 1, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"dl", 2, 1, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"bl", 3, 1, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"spl", 4, 1, false, true, false, false, false, false, false, false, {{0, 0}}},
    {"bpl", 5, 1, false, true, false, false, false, false, false, false, {{0, 0}}},
    {"sil", 6, 1, false, true, false, false, false, false, false, false, {{0, 0}}},
    {"dil", 7, 1, false, true, false, false, false, false, false, false, {{0, 0}}},
    {"r8b", 8, 1, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"r9b", 9, 1, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"r10b", 10, 1, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"r11b", 11, 1, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"r12b", 12, 1, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"r13b", 13, 1, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"r14b", 14, 1, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"r15b", 15, 1, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"ah", 4, 1, true, false, false, false, false, false, false, false, {{0, 0}}},
    {"ch", 5, 1, true, false, false, false, false, false, false, false, {{0, 0}}},
    {"dh", 6, 1, true, false, false, false, false, false, false, false, {{0, 0}}},
    {"bh", 7, 1, true, false, false, false, false, false, false, false, {{0, 0}}},
    {"xmm0", 0, 16, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"xmm1", 1, 16, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"xmm2", 2, 16, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"xmm3", 3, 16, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"xmm4", 4, 16, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"xmm5", 5, 16, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"xmm6", 6, 16, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"xmm7", 7, 16, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"xmm8", 8, 16, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"xmm9", 9, 16, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"xmm10", 10, 16, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"xmm11", 11, 16, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"xmm12", 12, 16, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"xmm13", 13, 16, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"xmm14", 14, 16, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"xmm15", 15, 16, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"xmm16", 16, 16, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"xmm17", 17, 16, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"xmm18", 18, 16, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"xmm19", 19, 16, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"xmm20", 20, 16, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"xmm21", 21, 16, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"xmm22", 22, 16, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"xmm23", 23, 16, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"xmm24", 24, 16, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"xmm25", 25, 16, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"xmm26", 26, 16, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"xmm27", 27, 16, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"xmm28", 28, 16, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"xmm29", 29, 16, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"xmm30", 30, 16, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"xmm31", 31, 16, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"ymm0", 0, 32, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"ymm1", 1, 32, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"ymm2", 2, 32, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"ymm3", 3, 32, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"ymm4", 4, 32, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"ymm5", 5, 32, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"ymm6", 6, 32, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"ymm7", 7, 32, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"ymm8", 8, 32, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"ymm9", 9, 32, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"ymm10", 10, 32, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"ymm11", 11, 32, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"ymm12", 12, 32, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"ymm13", 13, 32, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"ymm14", 14, 32, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"ymm15", 15, 32, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"ymm16", 16, 32, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"ymm17", 17, 32, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"ymm18", 18, 32, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"ymm19", 19, 32, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"ymm20", 20, 32, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"ymm21", 21, 32, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"ymm22", 22, 32, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"ymm23", 23, 32, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"ymm24", 24, 32, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"ymm25", 25, 32, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"ymm26", 26, 32, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"ymm27", 27, 32, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"ymm28", 28, 32, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"ymm29", 29, 32, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"ymm30", 30, 32, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"ymm31", 31, 32, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"zmm0", 0, 64, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"zmm1", 1, 64, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"zmm2", 2, 64, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"zmm3", 3, 64, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"zmm4", 4, 64, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"zmm5", 5, 64, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"zmm6", 6, 64, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"zmm7", 7, 64, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"zmm8", 8, 64, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"zmm9", 9, 64, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"zmm10", 10, 64, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"zmm11", 11, 64, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"zmm12", 12, 64, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"zmm13", 13, 64, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"zmm14", 14, 64, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"zmm15", 15, 64, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"zmm16", 16, 64, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"zmm17", 17, 64, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"zmm18", 18, 64, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"zmm19", 19, 64, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"zmm20", 20, 64, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"zmm21", 21, 64, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"zmm22", 22, 64, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"zmm23", 23, 64, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"zmm24", 24, 64, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"zmm25", 25, 64, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"zmm26", 26, 64, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"zmm27", 27, 64, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"zmm28", 28, 64, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"zmm29", 29, 64, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"zmm30", 30, 64, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"zmm31", 31, 64, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"k0", 0, 0, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"k1", 1, 0, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"k2", 2, 0, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"k3", 3, 0, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"k4", 4, 0, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"k5", 5, 0, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"k6", 6, 0, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"k7", 7, 0, false, false, false, false, false, false, false, false, {{0, 0}}},
    {"mm0", 0, 0, false, false, true, false, false, false, false, false, {{0, 0}}},
    {"mm1", 1, 0, false, false, true, false, false, false, false, false, {{0, 0}}},
    {"mm2", 2, 0, false, false, true, false, false, false, false, false, {{0, 0}}},
    {"mm3", 3, 0, false, false, true, false, false, false, false, false, {{0, 0}}},
    {"mm4", 4, 0, false, false, true, false, false, false, false, false, {{0, 0}}},
    {"mm5", 5, 0, false, false, true, false, false, false, false, false, {{0, 0}}},
    {"mm6", 6, 0, false, false, true, false, false, false, false, false, {{0, 0}}},
    {"mm7", 7, 0, false, false, true, false, false, false, false, false, {{0, 0}}},
    {"es", 0, 2, false, false, false, true, false, false, false, false, {{0, 0}}},
    {"cs", 1, 2, false, false, false, true, false, false, false, false, {{0, 0}}},
    {"ss", 2, 2, false, false, false, true, false, false, false, false, {{0, 0}}},
    {"ds", 3, 2, false, false, false, true, false, false, false, false, {{0, 0}}},
    {"fs", 4, 2, false, false, false, true, false, false, false, false, {{0x0000000000000004ull, 0x0000000000000000ull}}},
    {"gs", 5, 2, false, false, false, true, false, false, false, false, {{0x0000000000000004ull, 0x0000000000000000ull}}},
    {"cr0", 0, 0, false, false, false, false, true, false, false, false, {{0x0000000000000004ull, 0x0000000000000000ull}}},
    {"cr2", 2, 0, false, false, false, false, true, false, false, false, {{0x0000000000000004ull, 0x0000000000000000ull}}},
    {"cr3", 3, 0, false, false, false, false, true, false, false, false, {{0x0000000000000004ull, 0x0000000000000000ull}}},
    {"cr4", 4, 0, false, false, false, false, true, false, false, false, {{0x0000000000000004ull, 0x0000000000000000ull}}},
    {"cr8", 8, 0, false, false, false, false, true, false, false, false, {{0x0000000000000040ull, 0x0000000000000000ull}}},
    {"dr0", 0, 0, false, false, false, false, false, true, false, false, {{0x0000000000000004ull, 0x0000000000000000ull}}},
    {"dr1", 1, 0, false, false, false, false, false, true, false, false, {{0x0000000000000004ull, 0x0000000000000000ull}}},
    {"dr2", 2, 0, false, false, false, false, false, true, false, false, {{0x0000000000000004ull, 0x0000000000000000ull}}},
    {"dr3", 3, 0, false, false, false, false, false, true, false, false, {{0x0000000000000004ull, 0x0000000000000000ull}}},
    {"dr4", 4, 0, false, false, false, false, false, true, false, false, {{0x0000000000000004ull, 0x0000000000000000ull}}},
    {"dr5", 5, 0, false, false, false, false, false, true, false, false, {{0x0000000000000004ull, 0x0000000000000000ull}}},
    {"dr6", 6, 0, false, false, false, false, false, true, false, false, {{0x0000000000000004ull, 0x0000000000000000ull}}},
    {"dr7", 7, 0, false, false, false, false, false, true, false, false, {{0x0000000000000004ull, 0x0000000000000000ull}}},
    {"tr3", 3, 0, false, false, false, false, false, false, true, false, {{0x0000000000000004ull, 0x0000000000000000ull}}},
    {"tr4", 4, 0, false, false, false, false, false, false, true, false, {{0x0000000000000004ull, 0x0000000000000000ull}}},
    {"tr5", 5, 0, false, false, false, false, false, false, true, false, {{0x0000000000000004ull, 0x0000000000000000ull}}},
    {"tr6", 6, 0, false, false, false, false, false, false, true, false, {{0x0000000000000004ull, 0x0000000000000000ull}}},
    {"tr7", 7, 0, false, false, false, false, false, false, true, false, {{0x0000000000000004ull, 0x0000000000000000ull}}},
    {"tmm0", 0, 0, false, false, false, false, false, false, false, true, {{0, 0}}},
    {"tmm1", 1, 0, false, false, false, false, false, false, false, true, {{0, 0}}},
    {"tmm2", 2, 0, false, false, false, false, false, false, false, true, {{0, 0}}},
    {"tmm3", 3, 0, false, false, false, false, false, false, false, true, {{0, 0}}},
    {"tmm4", 4, 0, false, false, false, false, false, false, false, true, {{0, 0}}},
    {"tmm5", 5, 0, false, false, false, false, false, false, false, true, {{0, 0}}},
    {"tmm6", 6, 0, false, false, false, false, false, false, false, true, {{0, 0}}},
    {"tmm7", 7, 0, false, false, false, false, false, false, false, true, {{0, 0}}},
};

/* 寄存器名索引：按名字升序排列的 REGS[] 下标，供二分查找（ADR-0029）。
 * 由生成器按 reg_name_cmp 的 ASCII 折叠序排序，不要手改。 */
static const uint16_t REG_NAME_ORDER[] = {
    128, 112, 96, 131, 115, 101, 117, 99, 129, 113, 250, 251,
    252, 253, 254, 245, 97, 130, 103, 119, 114, 255, 256, 257,
    258, 259, 260, 261, 262, 247, 98, 80, 85, 83, 81, 87,
    82, 244, 86, 84, 248, 249, 228, 229, 230, 231, 232, 233,
    234, 235, 236, 237, 238, 239, 240, 241, 242, 243, 10, 122,
    90, 106, 11, 123, 91, 107, 12, 124, 92, 108, 13, 125,
    93, 109, 14, 126, 94, 110, 15, 127, 95, 111, 16, 64,
    32, 48, 17, 65, 33, 49, 18, 66, 34, 50, 19, 67,
    35, 51, 20, 68, 36, 52, 21, 69, 37, 53, 22, 70,
    38, 54, 23, 71, 39, 55, 24, 72, 40, 56, 25, 73,
    41, 57, 26, 74, 42, 58, 27, 75, 43, 59, 28, 76,
    44, 60, 29, 77, 45, 61, 30, 78, 46, 62, 31, 79,
    47, 63, 8, 120, 88, 104, 9, 121, 89, 105, 0, 5,
    3, 1, 7, 2, 6, 4, 102, 118, 100, 116, 246, 268,
    269, 270, 271, 272, 273, 274, 275, 263, 264, 265, 266, 267,
    132, 133, 142, 143, 144, 145, 146, 147, 148, 149, 150, 151,
    134, 152, 153, 154, 155, 156, 157, 158, 159, 160, 161, 135,
    162, 163, 136, 137, 138, 139, 140, 141, 164, 165, 174, 175,
    176, 177, 178, 179, 180, 181, 182, 183, 166, 184, 185, 186,
    187, 188, 189, 190, 191, 192, 193, 167, 194, 195, 168, 169,
    170, 171, 172, 173, 196, 197, 206, 207, 208, 209, 210, 211,
    212, 213, 214, 215, 198, 216, 217, 218, 219, 220, 221, 222,
    223, 224, 225, 199, 226, 227, 200, 201, 202, 203, 204, 205,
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

/* 单个能力位（0..CPU_FEAT_BITS-1）的显示名，位序与 cpus.dat 的 [isa]
 * 声明顺序一致。组合能力（数据行把 feat 写作 `a+b`）由 cpu_feat_name
 * 按位拆分后拼接。 */
static const char *const CPU_FEAT_NAMES[] = {
    "8086",
    "i286",
    "i386",
    "i486",
    "Pentium",
    "P6",
    "x86-64",
    "x87",
    "MMX",
    "CX8",
    "CX16",
    "SSE",
    "SSE2",
    "SSE3",
    "SSSE3",
    "SSE4.1",
    "SSE4.2",
    "RDTSCP",
    "POPCNT",
    "MOVBE",
    "ABM",
    "AVX",
    "XSAVE",
    "RDRAND",
    "BMI1",
    "AVX2",
    "AVX-512F",
    "3DNow!",
    "SSE4a",
    "FMA",
    "FMA4",
    "F16C",
    "BMI2",
    "AES-NI",
    "RDSEED",
    "PKU",
    "AVX-512CD",
    "AVX-512BW",
    "AVX-512DQ",
    "AVX-512VL",
    "AVX-512ER",
    "AVX-512PF",
    "VAES",
    "80186",
    "PCLMUL",
    "SHA",
    "ADX",
    "FSGSBASE",
    "VMX",
    "CET",
    "FXSR",
    "AVX-512IFMA",
    "AVX-512VBMI",
    "AVX-512VP2INTERSECT",
    "PREFETCHW",
    "PREFETCHWT1",
    "GFNI",
    "VPCLMULQDQ",
    "RDPID",
    "CLDEMOTE",
    "MOVDIR",
    "PTWRITE",
    "UINTR",
    "WAITPKG",
    "LKGS",
    "AVX-512VBMI2",
    "AVX-512BITALG",
    "AVX-512VPOPCNTDQ",
    "AVX-512VNNI",
    "ENQCMD",
    "AVX-512FP16",
    "AVX-512BF16",
    "AVX10.1",
    "AVX10.2",
    "AVX-NE-CONVERT",
    "AVX10.2-VNNI-INT8",
    "AVX10.2-VNNI-INT16",
    "PREFETCHI",
    "MOVRS",
    "AVX-VNNI",
    "AVX-VNNI-INT8",
    "AVX-VNNI-INT16",
    "TBM",
    "LWP",
    "XOP",
    "KeyLocker",
    "AESKLE",
    "WIDE_KL",
    "AMX-TILE",
    "AMX-INT8",
    "AMX-BF16",
    "AMX-FP16",
    "AMX-FP8",
    "AMX-TRANSPOSE",
    "AMX-MOVRS",
    "AMX-COMPLEX",
    "AMX-TF32",
    "AMX-AVX512",
    "SHA512",
    "SM3",
    "SM4",
    "RAO-INT",
    "AVX512BMM",
    "APX",
    "AVX5124FMAPS",
    "AVX5124VNNIW",
    "INVPCID",
    "SERIALIZE",
    "WBNOINVD",
    "SVM",
    "SGX",
    "SEV",
    "CLZERO",
    "MONITORX",
    "RDPRU",
};

static const char *cpu_feat_single_name(unsigned bit) {
    if (bit < sizeof CPU_FEAT_NAMES / sizeof CPU_FEAT_NAMES[0]) {
        return CPU_FEAT_NAMES[bit];
    }
    return "an unsupported instruction set";
}

/* 能力显示名。单键原样返回静态名；组合位用 " and " 连接写入 buf
 * （数据行的 feat 列允许 `a+b`，如 vaes+avx512f）。buf 为 NULL 或容量
 * 不足时退回笼统描述，不截断出半个名字。 */
static const char *cpu_feat_name(CpuFeat feat, char *buf, size_t cap) {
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

#endif /* TATUM_LANG_CPU_TABLES_H */
