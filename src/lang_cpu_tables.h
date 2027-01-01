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
    unsigned char vendor; /* 0 generic, 1 intel, 2 amd */
} CpuDef;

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

/* 寄存器表长度（由生成器按 regs.dat 行数固定）。 */
#define REGS_COUNT 276

/* 表定义与查找函数单一定义于 lang_cpu_tables.c（ADR-0029）。 */
extern const RegDef REGS[REGS_COUNT];
extern const uint16_t REG_NAME_ORDER[REGS_COUNT];

char cpu_fold(char c);
bool cpu_name_eq(const char *a, const char *b);
const CpuDef *cpu_lookup(const char *name);
const CpuDef *cpu_isa_lookup(const char *name);
const char *cpu_feat_name(CpuFeat feat, char *buf, size_t cap);
const char *cpu_feat_name_at(unsigned bit);
/* 处理器型号枚举（含别名行，表序即 cpus.dat 声明序）。TC-531 / ADR-0311 audit 用。 */
size_t cpu_model_count(void);
const CpuDef *cpu_model_at(size_t i);

#endif /* TATUM_LANG_CPU_TABLES_H */
