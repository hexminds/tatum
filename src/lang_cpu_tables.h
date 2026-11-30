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
#define CPU_FEAT_VAES (1ull << 41)
#define CPU_FEAT_I80186 (1ull << 42)
#define CPU_FEAT_PCLMUL (1ull << 43)
#define CPU_FEAT_SHA (1ull << 44)
#define CPU_FEAT_ADX (1ull << 45)
#define CPU_FEAT_FSGSBASE (1ull << 46)
#define CPU_FEAT_VMX (1ull << 47)
#define CPU_FEAT_CET (1ull << 48)
#define CPU_FEAT_FXSR (1ull << 49)
#define CPU_FEAT_AVX512IFMA (1ull << 50)
#define CPU_FEAT_AVX512VBMI (1ull << 51)
#define CPU_FEAT_AVX512VP2INTERSECT (1ull << 52)
#define CPU_FEAT_PREFETCHW (1ull << 53)
#define CPU_FEAT_PREFETCHWT1 (1ull << 54)
#define CPU_FEAT_GFNI (1ull << 55)
#define CPU_FEAT_VPCLMULQDQ (1ull << 56)
#define CPU_FEAT_RDPID (1ull << 57)
#define CPU_FEAT_CLDEMOTE (1ull << 58)
#define CPU_FEAT_MOVDIR (1ull << 59)
#define CPU_FEAT_PTWRITE (1ull << 60)
#define CPU_FEAT_UINTR (1ull << 61)
#define CPU_FEAT_WAITPKG (1ull << 62)
#define CPU_FEAT_LKGS (1ull << 63)

typedef struct {
    const char *name;
    CpuFeat     feat;
    unsigned    max_bits;
} CpuDef;

/* 处理器型号（含别名行）。查找时忽略大小写、'-'、'_' 与 '.'。 */
static const CpuDef CPU_DEFS[] = {
    {"8086", 0x0000000000000001ull, 16},
    {"8088", 0x0000000000000001ull, 16},
    {"80186", 0x0000040000000001ull, 16},
    {"i186", 0x0000040000000001ull, 16},
    {"80188", 0x0000040000000001ull, 16},
    {"i188", 0x0000040000000001ull, 16},
    {"80286", 0x0000040000000003ull, 16},
    {"286", 0x0000040000000003ull, 16},
    {"386dx", 0x0000040000000007ull, 32},
    {"80386", 0x0000040000000007ull, 32},
    {"386", 0x0000040000000007ull, 32},
    {"i386dx", 0x0000040000000007ull, 32},
    {"386sx", 0x0000040000000007ull, 32},
    {"i386sx", 0x0000040000000007ull, 32},
    {"486dx", 0x000004000000008Full, 32},
    {"80486", 0x000004000000008Full, 32},
    {"486", 0x000004000000008Full, 32},
    {"i486dx", 0x000004000000008Full, 32},
    {"486sx", 0x000004000000000Full, 32},
    {"i486sx", 0x000004000000000Full, 32},
    {"486dx2", 0x000004000000008Full, 32},
    {"i486dx2", 0x000004000000008Full, 32},
    {"486dx4", 0x000004000000008Full, 32},
    {"i486dx4", 0x000004000000008Full, 32},
    {"pentium", 0x00000400000002BFull, 32},
    {"p5", 0x00000400000002BFull, 32},
    {"pentium-pro", 0x00000400000002BFull, 32},
    {"p6", 0x00000400000002BFull, 32},
    {"pentium-mmx", 0x00000400000003BFull, 32},
    {"p5-mmx", 0x00000400000003BFull, 32},
    {"pentium2", 0x0002040000000FBFull, 32},
    {"pii", 0x0002040000000FBFull, 32},
    {"pentium3", 0x0000040000000FBFull, 32},
    {"piii", 0x0000040000000FBFull, 32},
    {"pentium4", 0x0000040000001FBFull, 32},
    {"p4", 0x0000040000001FBFull, 32},
    {"pentium-m", 0x0000040000001FBFull, 32},
    {"banias", 0x0000040000001FBFull, 32},
    {"prescott", 0x0000040000003FFFull, 64},
    {"pentium4-em64t", 0x0000040000003FFFull, 64},
    {"core", 0x0000040000007FFFull, 64},
    {"core2", 0x0000040000007FFFull, 64},
    {"penryn", 0x000004000000FFFFull, 64},
    {"nehalem", 0x000004000007FFFFull, 64},
    {"westmere", 0x000004010007FFFFull, 64},
    {"sandybridge", 0x00000401007FFFFFull, 64},
    {"ivybridge", 0x0000040100FFFFFFull, 64},
    {"haswell", 0x00000C01E3FFFFFFull, 64},
    {"broadwell", 0x00202C03E3FFFFFFull, 64},
    {"skylake", 0x00202C03E3FFFFFFull, 64},
    {"kabylake", 0x00200403E3FFFFFFull, 64},
    {"coffeelake", 0x00200403E3FFFFFFull, 64},
    {"icelake", 0x01BC0E7BE7FFFFFFull, 64},
    {"cometlake", 0x00200403E3FFFFFFull, 64},
    {"tigerlake", 0x01BC0E7FE7FFFFFFull, 64},
    {"alderlake", 0x00A00607E3FFFFFFull, 64},
    {"raptorlake", 0x00A00607E3FFFFFFull, 64},
    {"skylake-avx512", 0x00202C7FE7FFFFFFull, 64},
    {"avx512", 0x00202C7FE7FFFFFFull, 64},
    {"cascadelake", 0x00202C7FE7FFFFFFull, 64},
    {"sapphirerapids", 0x01BC0E7FE7FFFFFFull, 64},
    {"knl", 0x0060058807FFFFFFull, 64},
    {"xeon-phi-x200", 0x0060058807FFFFFFull, 64},
    {"am386", 0x0000040000000007ull, 32},
    {"am486", 0x000004000000008Full, 32},
    {"am5x86", 0x000004000000008Full, 32},
    {"k5", 0x000004000000009Full, 32},
    {"k6", 0x000004000000019Full, 32},
    {"k6-2", 0x002004000800019Full, 32},
    {"k6-3", 0x002004000800019Full, 32},
    {"athlon", 0x0022040008000FBFull, 32},
    {"k7", 0x0022040008000FBFull, 32},
    {"athlon-xp", 0x0020040008000FBFull, 32},
    {"k8", 0x0020040008001FFFull, 64},
    {"athlon64", 0x0020040008001FFFull, 64},
    {"k10", 0x0020040018003FFFull, 64},
    {"phenom", 0x0020040018003FFFull, 64},
    {"bulldozer", 0x00200401107FFFFFull, 64},
    {"fx", 0x00200401107FFFFFull, 64},
    {"piledriver", 0x0020040171FFFFFFull, 64},
    {"steamroller", 0x0020040171FFFFFFull, 64},
    {"excavator", 0x0020040171FFFFFFull, 64},
    {"zen", 0x00200403F3FFFFFFull, 64},
    {"zen2", 0x00200403F3FFFFFFull, 64},
    {"zen3", 0x00200603F3FFFFFFull, 64},
    {"zen4", 0x01BC3E7BF7FFFFFFull, 64},
    {"x64", 0x0000040000001E7Full, 64},
    {"generic64", 0x0000040000001E7Full, 64},
    {"baseline", 0x0000040000001E7Full, 64},
};

/* 指令集级别：与处理器模式无关，max_bits 恒为 64。 */
static const CpuDef ISA_DEFS[] = {
    {"i8086", 0x0000000000000001ull, 64},
    {"i286", 0x0000040000000003ull, 64},
    {"i386", 0x0000040000000007ull, 64},
    {"i486", 0x000004000000000Full, 64},
    {"i586", 0x000004000000001Full, 64},
    {"i686", 0x000004000000003Full, 64},
    {"x86-64", 0x0000040000001E7Full, 64},
    {"x87", 0x0000000000000080ull, 64},
    {"mmx", 0x0000000000000100ull, 64},
    {"cx8", 0x000004000000023Full, 64},
    {"cx16", 0x000004000000063Full, 64},
    {"sse", 0x0000040000000E3Full, 64},
    {"sse2", 0x0000040000001E3Full, 64},
    {"sse3", 0x0000040000003E3Full, 64},
    {"ssse3", 0x0000040000007E3Full, 64},
    {"sse41", 0x000004000000FE3Full, 64},
    {"sse42", 0x000004000001FE3Full, 64},
    {"rdtscp", 0x000004000003FE3Full, 64},
    {"popcnt", 0x000004000007FE3Full, 64},
    {"movbe", 0x00000400000FFE3Full, 64},
    {"abm", 0x00000400001FFE3Full, 64},
    {"avx", 0x00000400003FFE3Full, 64},
    {"xsave", 0x00000400007FFE3Full, 64},
    {"rdrand", 0x0000040000FFFE3Full, 64},
    {"bmi1", 0x0000040001FFFE3Full, 64},
    {"avx2", 0x0000040003FFFE3Full, 64},
    {"avx512f", 0x0000040007FFFE3Full, 64},
    {"amd3dnow", 0x0000000008000100ull, 64},
    {"sse4a", 0x0000040010003E3Full, 64},
    {"fma", 0x00000400203FFE3Full, 64},
    {"f16c", 0x00000400403FFE3Full, 64},
    {"bmi2", 0x0000040081FFFE3Full, 64},
    {"aes", 0x000004010001FE3Full, 64},
    {"rdseed", 0x0000040203FFFE3Full, 64},
    {"pku", 0x0000040603FFFE3Full, 64},
    {"avx512cd", 0x0000040807FFFE3Full, 64},
    {"avx512bw", 0x0000041007FFFE3Full, 64},
    {"avx512dq", 0x0000042007FFFE3Full, 64},
    {"avx512vl", 0x0000044007FFFE3Full, 64},
    {"avx512er", 0x0000048007FFFE3Full, 64},
    {"avx512pf", 0x0000050007FFFE3Full, 64},
    {"vaes", 0x00000601003FFE3Full, 64},
    {"i80186", 0x0000040000000001ull, 64},
    {"pclmul", 0x00000C010001FE3Full, 64},
    {"sha", 0x000014010001FE3Full, 64},
    {"adx", 0x0000240001FFFE3Full, 64},
    {"fsgsbase", 0x0000440000001E7Full, 64},
    {"vmx", 0x0000840000001E7Full, 64},
    {"cet", 0x0001040000001E7Full, 64},
    {"fxsr", 0x0002040000000E3Full, 64},
    {"avx512ifma", 0x0004040007FFFE3Full, 64},
    {"avx512vbmi", 0x0008041007FFFE3Full, 64},
    {"avx512vp2intersect", 0x0010040007FFFE3Full, 64},
    {"prefetchw", 0x0020000000000000ull, 64},
    {"prefetchwt1", 0x0040040007FFFE3Full, 64},
    {"gfni", 0x00800400003FFE3Full, 64},
    {"vpclmulqdq", 0x01000C01003FFE3Full, 64},
    {"rdpid", 0x0200000000000000ull, 64},
    {"cldemote", 0x0400000000000000ull, 64},
    {"movdir", 0x0800000000000000ull, 64},
    {"ptwrite", 0x1000000000000000ull, 64},
    {"uintr", 0x2000000000000000ull, 64},
    {"waitpkg", 0x4000000000000000ull, 64},
    {"lkgs", 0x8000000000000000ull, 64},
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
    CpuFeat     cpu;       /* 最低可用的能力位（fs/gs = CPU_FEAT_I386）；0 = 无要求 */
} RegDef;

/* 寄存器表（数据源：tools/regs.dat），按声明顺序排列；
 * 按名字查找走 REG_NAME_ORDER 的二分（ADR-0029），不扫描本表。 */
static const RegDef REGS[] = {
    {"rax", 0, 8, false, false, false, false, false, false, false, 0},
    {"rcx", 1, 8, false, false, false, false, false, false, false, 0},
    {"rdx", 2, 8, false, false, false, false, false, false, false, 0},
    {"rbx", 3, 8, false, false, false, false, false, false, false, 0},
    {"rsp", 4, 8, false, false, false, false, false, false, false, 0},
    {"rbp", 5, 8, false, false, false, false, false, false, false, 0},
    {"rsi", 6, 8, false, false, false, false, false, false, false, 0},
    {"rdi", 7, 8, false, false, false, false, false, false, false, 0},
    {"r8", 8, 8, false, false, false, false, false, false, false, 0},
    {"r9", 9, 8, false, false, false, false, false, false, false, 0},
    {"r10", 10, 8, false, false, false, false, false, false, false, 0},
    {"r11", 11, 8, false, false, false, false, false, false, false, 0},
    {"r12", 12, 8, false, false, false, false, false, false, false, 0},
    {"r13", 13, 8, false, false, false, false, false, false, false, 0},
    {"r14", 14, 8, false, false, false, false, false, false, false, 0},
    {"r15", 15, 8, false, false, false, false, false, false, false, 0},
    {"eax", 0, 4, false, false, false, false, false, false, false, 0},
    {"ecx", 1, 4, false, false, false, false, false, false, false, 0},
    {"edx", 2, 4, false, false, false, false, false, false, false, 0},
    {"ebx", 3, 4, false, false, false, false, false, false, false, 0},
    {"esp", 4, 4, false, false, false, false, false, false, false, 0},
    {"ebp", 5, 4, false, false, false, false, false, false, false, 0},
    {"esi", 6, 4, false, false, false, false, false, false, false, 0},
    {"edi", 7, 4, false, false, false, false, false, false, false, 0},
    {"r8d", 8, 4, false, false, false, false, false, false, false, 0},
    {"r9d", 9, 4, false, false, false, false, false, false, false, 0},
    {"r10d", 10, 4, false, false, false, false, false, false, false, 0},
    {"r11d", 11, 4, false, false, false, false, false, false, false, 0},
    {"r12d", 12, 4, false, false, false, false, false, false, false, 0},
    {"r13d", 13, 4, false, false, false, false, false, false, false, 0},
    {"r14d", 14, 4, false, false, false, false, false, false, false, 0},
    {"r15d", 15, 4, false, false, false, false, false, false, false, 0},
    {"ax", 0, 2, false, false, false, false, false, false, false, 0},
    {"cx", 1, 2, false, false, false, false, false, false, false, 0},
    {"dx", 2, 2, false, false, false, false, false, false, false, 0},
    {"bx", 3, 2, false, false, false, false, false, false, false, 0},
    {"sp", 4, 2, false, false, false, false, false, false, false, 0},
    {"bp", 5, 2, false, false, false, false, false, false, false, 0},
    {"si", 6, 2, false, false, false, false, false, false, false, 0},
    {"di", 7, 2, false, false, false, false, false, false, false, 0},
    {"r8w", 8, 2, false, false, false, false, false, false, false, 0},
    {"r9w", 9, 2, false, false, false, false, false, false, false, 0},
    {"r10w", 10, 2, false, false, false, false, false, false, false, 0},
    {"r11w", 11, 2, false, false, false, false, false, false, false, 0},
    {"r12w", 12, 2, false, false, false, false, false, false, false, 0},
    {"r13w", 13, 2, false, false, false, false, false, false, false, 0},
    {"r14w", 14, 2, false, false, false, false, false, false, false, 0},
    {"r15w", 15, 2, false, false, false, false, false, false, false, 0},
    {"al", 0, 1, false, false, false, false, false, false, false, 0},
    {"cl", 1, 1, false, false, false, false, false, false, false, 0},
    {"dl", 2, 1, false, false, false, false, false, false, false, 0},
    {"bl", 3, 1, false, false, false, false, false, false, false, 0},
    {"spl", 4, 1, false, true, false, false, false, false, false, 0},
    {"bpl", 5, 1, false, true, false, false, false, false, false, 0},
    {"sil", 6, 1, false, true, false, false, false, false, false, 0},
    {"dil", 7, 1, false, true, false, false, false, false, false, 0},
    {"r8b", 8, 1, false, false, false, false, false, false, false, 0},
    {"r9b", 9, 1, false, false, false, false, false, false, false, 0},
    {"r10b", 10, 1, false, false, false, false, false, false, false, 0},
    {"r11b", 11, 1, false, false, false, false, false, false, false, 0},
    {"r12b", 12, 1, false, false, false, false, false, false, false, 0},
    {"r13b", 13, 1, false, false, false, false, false, false, false, 0},
    {"r14b", 14, 1, false, false, false, false, false, false, false, 0},
    {"r15b", 15, 1, false, false, false, false, false, false, false, 0},
    {"ah", 4, 1, true, false, false, false, false, false, false, 0},
    {"ch", 5, 1, true, false, false, false, false, false, false, 0},
    {"dh", 6, 1, true, false, false, false, false, false, false, 0},
    {"bh", 7, 1, true, false, false, false, false, false, false, 0},
    {"xmm0", 0, 16, false, false, false, false, false, false, false, 0},
    {"xmm1", 1, 16, false, false, false, false, false, false, false, 0},
    {"xmm2", 2, 16, false, false, false, false, false, false, false, 0},
    {"xmm3", 3, 16, false, false, false, false, false, false, false, 0},
    {"xmm4", 4, 16, false, false, false, false, false, false, false, 0},
    {"xmm5", 5, 16, false, false, false, false, false, false, false, 0},
    {"xmm6", 6, 16, false, false, false, false, false, false, false, 0},
    {"xmm7", 7, 16, false, false, false, false, false, false, false, 0},
    {"xmm8", 8, 16, false, false, false, false, false, false, false, 0},
    {"xmm9", 9, 16, false, false, false, false, false, false, false, 0},
    {"xmm10", 10, 16, false, false, false, false, false, false, false, 0},
    {"xmm11", 11, 16, false, false, false, false, false, false, false, 0},
    {"xmm12", 12, 16, false, false, false, false, false, false, false, 0},
    {"xmm13", 13, 16, false, false, false, false, false, false, false, 0},
    {"xmm14", 14, 16, false, false, false, false, false, false, false, 0},
    {"xmm15", 15, 16, false, false, false, false, false, false, false, 0},
    {"xmm16", 16, 16, false, false, false, false, false, false, false, 0},
    {"xmm17", 17, 16, false, false, false, false, false, false, false, 0},
    {"xmm18", 18, 16, false, false, false, false, false, false, false, 0},
    {"xmm19", 19, 16, false, false, false, false, false, false, false, 0},
    {"xmm20", 20, 16, false, false, false, false, false, false, false, 0},
    {"xmm21", 21, 16, false, false, false, false, false, false, false, 0},
    {"xmm22", 22, 16, false, false, false, false, false, false, false, 0},
    {"xmm23", 23, 16, false, false, false, false, false, false, false, 0},
    {"xmm24", 24, 16, false, false, false, false, false, false, false, 0},
    {"xmm25", 25, 16, false, false, false, false, false, false, false, 0},
    {"xmm26", 26, 16, false, false, false, false, false, false, false, 0},
    {"xmm27", 27, 16, false, false, false, false, false, false, false, 0},
    {"xmm28", 28, 16, false, false, false, false, false, false, false, 0},
    {"xmm29", 29, 16, false, false, false, false, false, false, false, 0},
    {"xmm30", 30, 16, false, false, false, false, false, false, false, 0},
    {"xmm31", 31, 16, false, false, false, false, false, false, false, 0},
    {"ymm0", 0, 32, false, false, false, false, false, false, false, 0},
    {"ymm1", 1, 32, false, false, false, false, false, false, false, 0},
    {"ymm2", 2, 32, false, false, false, false, false, false, false, 0},
    {"ymm3", 3, 32, false, false, false, false, false, false, false, 0},
    {"ymm4", 4, 32, false, false, false, false, false, false, false, 0},
    {"ymm5", 5, 32, false, false, false, false, false, false, false, 0},
    {"ymm6", 6, 32, false, false, false, false, false, false, false, 0},
    {"ymm7", 7, 32, false, false, false, false, false, false, false, 0},
    {"ymm8", 8, 32, false, false, false, false, false, false, false, 0},
    {"ymm9", 9, 32, false, false, false, false, false, false, false, 0},
    {"ymm10", 10, 32, false, false, false, false, false, false, false, 0},
    {"ymm11", 11, 32, false, false, false, false, false, false, false, 0},
    {"ymm12", 12, 32, false, false, false, false, false, false, false, 0},
    {"ymm13", 13, 32, false, false, false, false, false, false, false, 0},
    {"ymm14", 14, 32, false, false, false, false, false, false, false, 0},
    {"ymm15", 15, 32, false, false, false, false, false, false, false, 0},
    {"ymm16", 16, 32, false, false, false, false, false, false, false, 0},
    {"ymm17", 17, 32, false, false, false, false, false, false, false, 0},
    {"ymm18", 18, 32, false, false, false, false, false, false, false, 0},
    {"ymm19", 19, 32, false, false, false, false, false, false, false, 0},
    {"ymm20", 20, 32, false, false, false, false, false, false, false, 0},
    {"ymm21", 21, 32, false, false, false, false, false, false, false, 0},
    {"ymm22", 22, 32, false, false, false, false, false, false, false, 0},
    {"ymm23", 23, 32, false, false, false, false, false, false, false, 0},
    {"ymm24", 24, 32, false, false, false, false, false, false, false, 0},
    {"ymm25", 25, 32, false, false, false, false, false, false, false, 0},
    {"ymm26", 26, 32, false, false, false, false, false, false, false, 0},
    {"ymm27", 27, 32, false, false, false, false, false, false, false, 0},
    {"ymm28", 28, 32, false, false, false, false, false, false, false, 0},
    {"ymm29", 29, 32, false, false, false, false, false, false, false, 0},
    {"ymm30", 30, 32, false, false, false, false, false, false, false, 0},
    {"ymm31", 31, 32, false, false, false, false, false, false, false, 0},
    {"zmm0", 0, 64, false, false, false, false, false, false, false, 0},
    {"zmm1", 1, 64, false, false, false, false, false, false, false, 0},
    {"zmm2", 2, 64, false, false, false, false, false, false, false, 0},
    {"zmm3", 3, 64, false, false, false, false, false, false, false, 0},
    {"zmm4", 4, 64, false, false, false, false, false, false, false, 0},
    {"zmm5", 5, 64, false, false, false, false, false, false, false, 0},
    {"zmm6", 6, 64, false, false, false, false, false, false, false, 0},
    {"zmm7", 7, 64, false, false, false, false, false, false, false, 0},
    {"zmm8", 8, 64, false, false, false, false, false, false, false, 0},
    {"zmm9", 9, 64, false, false, false, false, false, false, false, 0},
    {"zmm10", 10, 64, false, false, false, false, false, false, false, 0},
    {"zmm11", 11, 64, false, false, false, false, false, false, false, 0},
    {"zmm12", 12, 64, false, false, false, false, false, false, false, 0},
    {"zmm13", 13, 64, false, false, false, false, false, false, false, 0},
    {"zmm14", 14, 64, false, false, false, false, false, false, false, 0},
    {"zmm15", 15, 64, false, false, false, false, false, false, false, 0},
    {"zmm16", 16, 64, false, false, false, false, false, false, false, 0},
    {"zmm17", 17, 64, false, false, false, false, false, false, false, 0},
    {"zmm18", 18, 64, false, false, false, false, false, false, false, 0},
    {"zmm19", 19, 64, false, false, false, false, false, false, false, 0},
    {"zmm20", 20, 64, false, false, false, false, false, false, false, 0},
    {"zmm21", 21, 64, false, false, false, false, false, false, false, 0},
    {"zmm22", 22, 64, false, false, false, false, false, false, false, 0},
    {"zmm23", 23, 64, false, false, false, false, false, false, false, 0},
    {"zmm24", 24, 64, false, false, false, false, false, false, false, 0},
    {"zmm25", 25, 64, false, false, false, false, false, false, false, 0},
    {"zmm26", 26, 64, false, false, false, false, false, false, false, 0},
    {"zmm27", 27, 64, false, false, false, false, false, false, false, 0},
    {"zmm28", 28, 64, false, false, false, false, false, false, false, 0},
    {"zmm29", 29, 64, false, false, false, false, false, false, false, 0},
    {"zmm30", 30, 64, false, false, false, false, false, false, false, 0},
    {"zmm31", 31, 64, false, false, false, false, false, false, false, 0},
    {"k0", 0, 0, false, false, false, false, false, false, false, 0},
    {"k1", 1, 0, false, false, false, false, false, false, false, 0},
    {"k2", 2, 0, false, false, false, false, false, false, false, 0},
    {"k3", 3, 0, false, false, false, false, false, false, false, 0},
    {"k4", 4, 0, false, false, false, false, false, false, false, 0},
    {"k5", 5, 0, false, false, false, false, false, false, false, 0},
    {"k6", 6, 0, false, false, false, false, false, false, false, 0},
    {"k7", 7, 0, false, false, false, false, false, false, false, 0},
    {"mm0", 0, 0, false, false, true, false, false, false, false, 0},
    {"mm1", 1, 0, false, false, true, false, false, false, false, 0},
    {"mm2", 2, 0, false, false, true, false, false, false, false, 0},
    {"mm3", 3, 0, false, false, true, false, false, false, false, 0},
    {"mm4", 4, 0, false, false, true, false, false, false, false, 0},
    {"mm5", 5, 0, false, false, true, false, false, false, false, 0},
    {"mm6", 6, 0, false, false, true, false, false, false, false, 0},
    {"mm7", 7, 0, false, false, true, false, false, false, false, 0},
    {"es", 0, 2, false, false, false, true, false, false, false, 0},
    {"cs", 1, 2, false, false, false, true, false, false, false, 0},
    {"ss", 2, 2, false, false, false, true, false, false, false, 0},
    {"ds", 3, 2, false, false, false, true, false, false, false, 0},
    {"fs", 4, 2, false, false, false, true, false, false, false, CPU_FEAT_I386},
    {"gs", 5, 2, false, false, false, true, false, false, false, CPU_FEAT_I386},
    {"cr0", 0, 0, false, false, false, false, true, false, false, CPU_FEAT_I386},
    {"cr2", 2, 0, false, false, false, false, true, false, false, CPU_FEAT_I386},
    {"cr3", 3, 0, false, false, false, false, true, false, false, CPU_FEAT_I386},
    {"cr4", 4, 0, false, false, false, false, true, false, false, CPU_FEAT_I386},
    {"cr8", 8, 0, false, false, false, false, true, false, false, CPU_FEAT_X8664},
    {"dr0", 0, 0, false, false, false, false, false, true, false, CPU_FEAT_I386},
    {"dr1", 1, 0, false, false, false, false, false, true, false, CPU_FEAT_I386},
    {"dr2", 2, 0, false, false, false, false, false, true, false, CPU_FEAT_I386},
    {"dr3", 3, 0, false, false, false, false, false, true, false, CPU_FEAT_I386},
    {"dr4", 4, 0, false, false, false, false, false, true, false, CPU_FEAT_I386},
    {"dr5", 5, 0, false, false, false, false, false, true, false, CPU_FEAT_I386},
    {"dr6", 6, 0, false, false, false, false, false, true, false, CPU_FEAT_I386},
    {"dr7", 7, 0, false, false, false, false, false, true, false, CPU_FEAT_I386},
    {"tr3", 3, 0, false, false, false, false, false, false, true, CPU_FEAT_I386},
    {"tr4", 4, 0, false, false, false, false, false, false, true, CPU_FEAT_I386},
    {"tr5", 5, 0, false, false, false, false, false, false, true, CPU_FEAT_I386},
    {"tr6", 6, 0, false, false, false, false, false, false, true, CPU_FEAT_I386},
    {"tr7", 7, 0, false, false, false, false, false, false, true, CPU_FEAT_I386},
};

/* 寄存器名索引：按名字升序排列的 REGS[] 下标，供二分查找（ADR-0029）。
 * 由生成器按 reg_name_cmp 的 ASCII 折叠序排序，不要手改。 */
static const uint16_t REG_NAME_ORDER[] = {
    64, 48, 32, 67, 51, 37, 53, 35, 65, 49, 186, 187,
    188, 189, 190, 181, 33, 66, 39, 55, 50, 191, 192, 193,
    194, 195, 196, 197, 198, 183, 34, 16, 21, 19, 17, 23,
    18, 180, 22, 20, 184, 185, 164, 165, 166, 167, 168, 169,
    170, 171, 172, 173, 174, 175, 176, 177, 178, 179, 10, 58,
    26, 42, 11, 59, 27, 43, 12, 60, 28, 44, 13, 61,
    29, 45, 14, 62, 30, 46, 15, 63, 31, 47, 8, 56,
    24, 40, 9, 57, 25, 41, 0, 5, 3, 1, 7, 2,
    6, 4, 38, 54, 36, 52, 182, 199, 200, 201, 202, 203,
    68, 69, 78, 79, 80, 81, 82, 83, 84, 85, 86, 87,
    70, 88, 89, 90, 91, 92, 93, 94, 95, 96, 97, 71,
    98, 99, 72, 73, 74, 75, 76, 77, 100, 101, 110, 111,
    112, 113, 114, 115, 116, 117, 118, 119, 102, 120, 121, 122,
    123, 124, 125, 126, 127, 128, 129, 103, 130, 131, 104, 105,
    106, 107, 108, 109, 132, 133, 142, 143, 144, 145, 146, 147,
    148, 149, 150, 151, 134, 152, 153, 154, 155, 156, 157, 158,
    159, 160, 161, 135, 162, 163, 136, 137, 138, 139, 140, 141,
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

/* 单个能力位（0..63）的显示名，位序与 cpus.dat 的 [isa] 声明顺序一致。
 * 组合能力（数据行把 feat 写作 `a+b`）由 cpu_feat_name 按位拆分后拼接。 */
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
    for (unsigned b = 0; b < 64; b++) {
        if (((feat >> b) & 1ull) == 0) {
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
