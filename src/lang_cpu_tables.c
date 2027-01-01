/* 自动生成文件，请勿手工编辑。
 * 生成器：tools/gen_cpu_tables.py（数据源：tools/cpus.dat、tools/regs.dat）
 * 重新生成：python tools/gen_cpu_tables.py
 *
 * 单一定义（ADR-0029）：处理器型号表、指令集级别表、寄存器表、
 * 寄存器名索引与查找/显示函数。对外声明见 lang_cpu_tables.h。
 */
#include "lang_cpu_tables.h"

/* 处理器型号（含别名行）。查找时忽略大小写、'-'、'_' 与 '.'。 */
static const CpuDef CPU_DEFS[] = {
    {"8086", {{0x0000000000000001ull, 0x0000000000000000ull}}, 16, 1},
    {"8088", {{0x0000000000000001ull, 0x0000000000000000ull}}, 16, 1},
    {"80186", {{0x0000080000000001ull, 0x0000000000000000ull}}, 16, 1},
    {"i186", {{0x0000080000000001ull, 0x0000000000000000ull}}, 16, 1},
    {"80188", {{0x0000080000000001ull, 0x0000000000000000ull}}, 16, 1},
    {"i188", {{0x0000080000000001ull, 0x0000000000000000ull}}, 16, 1},
    {"80286", {{0x0000080000000003ull, 0x0000000000000000ull}}, 16, 1},
    {"286", {{0x0000080000000003ull, 0x0000000000000000ull}}, 16, 1},
    {"386dx", {{0x0000080000000007ull, 0x0000000000000000ull}}, 32, 1},
    {"80386", {{0x0000080000000007ull, 0x0000000000000000ull}}, 32, 1},
    {"386", {{0x0000080000000007ull, 0x0000000000000000ull}}, 32, 1},
    {"i386dx", {{0x0000080000000007ull, 0x0000000000000000ull}}, 32, 1},
    {"386sx", {{0x0000080000000007ull, 0x0000000000000000ull}}, 32, 1},
    {"i386sx", {{0x0000080000000007ull, 0x0000000000000000ull}}, 32, 1},
    {"486dx", {{0x000008000000008Full, 0x0000000000000000ull}}, 32, 1},
    {"80486", {{0x000008000000008Full, 0x0000000000000000ull}}, 32, 1},
    {"486", {{0x000008000000008Full, 0x0000000000000000ull}}, 32, 1},
    {"i486dx", {{0x000008000000008Full, 0x0000000000000000ull}}, 32, 1},
    {"486sx", {{0x000008000000000Full, 0x0000000000000000ull}}, 32, 1},
    {"i486sx", {{0x000008000000000Full, 0x0000000000000000ull}}, 32, 1},
    {"486dx2", {{0x000008000000008Full, 0x0000000000000000ull}}, 32, 1},
    {"i486dx2", {{0x000008000000008Full, 0x0000000000000000ull}}, 32, 1},
    {"486dx4", {{0x000008000000008Full, 0x0000000000000000ull}}, 32, 1},
    {"i486dx4", {{0x000008000000008Full, 0x0000000000000000ull}}, 32, 1},
    {"pentium", {{0x00000800000002BFull, 0x0000000000000000ull}}, 32, 1},
    {"p5", {{0x00000800000002BFull, 0x0000000000000000ull}}, 32, 1},
    {"pentium-pro", {{0x00000800000002BFull, 0x0000000000000000ull}}, 32, 1},
    {"p6", {{0x00000800000002BFull, 0x0000000000000000ull}}, 32, 1},
    {"pentium-mmx", {{0x00000800000003BFull, 0x0000000000000000ull}}, 32, 1},
    {"p5-mmx", {{0x00000800000003BFull, 0x0000000000000000ull}}, 32, 1},
    {"pentium2", {{0x00040800000003BFull, 0x0000000000000000ull}}, 32, 1},
    {"pii", {{0x00040800000003BFull, 0x0000000000000000ull}}, 32, 1},
    {"pentium3", {{0x0004080000000FBFull, 0x0000000000000000ull}}, 32, 1},
    {"piii", {{0x0004080000000FBFull, 0x0000000000000000ull}}, 32, 1},
    {"pentium4", {{0x0004080000001FBFull, 0x0000000000000000ull}}, 32, 1},
    {"p4", {{0x0004080000001FBFull, 0x0000000000000000ull}}, 32, 1},
    {"pentium-m", {{0x0004080000001FBFull, 0x0000000000000000ull}}, 32, 1},
    {"banias", {{0x0004080000001FBFull, 0x0000000000000000ull}}, 32, 1},
    {"prescott", {{0x0004080000003FFFull, 0x0000000000000000ull}}, 64, 1},
    {"pentium4-em64t", {{0x0004080000003FFFull, 0x0000000000000000ull}}, 64, 1},
    {"core", {{0x0004080000007FFFull, 0x0000000000000000ull}}, 64, 1},
    {"core2", {{0x0004080000007FFFull, 0x0000000000000000ull}}, 64, 1},
    {"penryn", {{0x000408000000FFFFull, 0x0000000000000000ull}}, 64, 1},
    {"nehalem", {{0x000408000007FFFFull, 0x0000000000000000ull}}, 64, 1},
    {"westmere", {{0x000418020007FFFFull, 0x0000000000000000ull}}, 64, 1},
    {"sandybridge", {{0x00041802007FFFFFull, 0x0000000000000000ull}}, 64, 1},
    {"ivybridge", {{0x0004980200FFFFFFull, 0x0000000000000000ull}}, 64, 1},
    {"haswell", {{0x00049803A3FFFFFFull, 0x0000000000000000ull}}, 64, 1},
    {"broadwell", {{0x0044D807A3FFFFFFull, 0x0000000000000000ull}}, 64, 1},
    {"skylake", {{0x0044D807A3FFFFFFull, 0x0000000000000000ull}}, 64, 1},
    {"kabylake", {{0x00449807A3FFFFFFull, 0x0000000000000000ull}}, 64, 1},
    {"coffeelake", {{0x00449807A3FFFFFFull, 0x0000000000000000ull}}, 64, 1},
    {"icelake", {{0x077C9CF7A7FFFFFFull, 0x000000000000001Eull}}, 64, 1},
    {"cometlake", {{0x00449807A3FFFFFFull, 0x0000000000000000ull}}, 64, 1},
    {"tigerlake", {{0x077E9CFFA7FFFFFFull, 0x0000000000E00000ull}}, 64, 1},
    {"alderlake", {{0x05469C0FA3FFFFFFull, 0x0000080000E08000ull}}, 64, 1},
    {"raptorlake", {{0x05469C0FA3FFFFFFull, 0x0000080000E08000ull}}, 64, 1},
    {"skylake-avx512", {{0x0044D8FFA7FFFFFFull, 0x0000000000000000ull}}, 64, 1},
    {"avx512", {{0x0044D8FFA7FFFFFFull, 0x0000000000000000ull}}, 64, 1},
    {"cascadelake", {{0x0044D8FFA7FFFFFFull, 0x0000000000000000ull}}, 64, 1},
    {"sapphirerapids", {{0x0F7E9CFFA7FFFFFFull, 0x00000800070084DEull}}, 64, 1},
    {"knl", {{0x00C4DB17A7FFFFFFull, 0x0000000000000000ull}}, 64, 1},
    {"xeon-phi-x200", {{0x00C4DB17A7FFFFFFull, 0x0000000000000000ull}}, 64, 1},
    {"am386", {{0x0000080000000007ull, 0x0000000000000000ull}}, 32, 2},
    {"am486", {{0x000008000000008Full, 0x0000000000000000ull}}, 32, 2},
    {"am5x86", {{0x000008000000008Full, 0x0000000000000000ull}}, 32, 2},
    {"k5", {{0x000008000000009Full, 0x0000000000000000ull}}, 32, 2},
    {"k6", {{0x000008000000019Full, 0x0000000000000000ull}}, 32, 2},
    {"k6-2", {{0x004008000800019Full, 0x0000000000000000ull}}, 32, 2},
    {"k6-3", {{0x004008000800019Full, 0x0000000000000000ull}}, 32, 2},
    {"athlon", {{0x00440800080003BFull, 0x0000000000000000ull}}, 32, 2},
    {"k7", {{0x00440800080003BFull, 0x0000000000000000ull}}, 32, 2},
    {"athlon-xp", {{0x0044080008000FBFull, 0x0000000000000000ull}}, 32, 2},
    {"k8", {{0x0044080008001FFFull, 0x0000000000000000ull}}, 64, 2},
    {"athlon64", {{0x0044080008001FFFull, 0x0000000000000000ull}}, 64, 2},
    {"k10", {{0x0044080018003FFFull, 0x0000000000000000ull}}, 64, 2},
    {"phenom", {{0x0044080018003FFFull, 0x0000000000000000ull}}, 64, 2},
    {"bulldozer", {{0x00441802507FFFFFull, 0x00000000001C0000ull}}, 64, 2},
    {"fx", {{0x00441802507FFFFFull, 0x00000000001C0000ull}}, 64, 2},
    {"piledriver", {{0x00441802F1FFFFFFull, 0x00000000001C0000ull}}, 64, 2},
    {"steamroller", {{0x00449802F1FFFFFFull, 0x00000000001C0000ull}}, 64, 2},
    {"excavator", {{0x00449803F3FFFFFFull, 0x00000000001C0000ull}}, 64, 2},
    {"zen", {{0x00449807B3FFFFFFull, 0x0000000000000000ull}}, 64, 2},
    {"zen2", {{0x04449807B3FFFFFFull, 0x0000000000000000ull}}, 64, 2},
    {"zen3", {{0x04469C07B3FFFFFFull, 0x0000000000000000ull}}, 64, 2},
    {"zen4", {{0x077EFCF7B7FFFFFFull, 0x000000000000809Eull}}, 64, 2},
    {"x64", {{0x0004080000001E7Full, 0x0000000000000000ull}}, 64, 0},
    {"generic64", {{0x0004080000001E7Full, 0x0000000000000000ull}}, 64, 0},
    {"baseline", {{0x0004080000001E7Full, 0x0000000000000000ull}}, 64, 0},
};

/* 指令集级别：与处理器模式无关，max_bits 恒为 64，vendor 恒为 generic。 */
static const CpuDef ISA_DEFS[] = {
    {"i8086", {{0x0000000000000001ull, 0x0000000000000000ull}}, 64, 0},
    {"i286", {{0x0000080000000003ull, 0x0000000000000000ull}}, 64, 0},
    {"i386", {{0x0000080000000007ull, 0x0000000000000000ull}}, 64, 0},
    {"i486", {{0x000008000000000Full, 0x0000000000000000ull}}, 64, 0},
    {"i586", {{0x000008000000001Full, 0x0000000000000000ull}}, 64, 0},
    {"i686", {{0x000008000000003Full, 0x0000000000000000ull}}, 64, 0},
    {"x86-64", {{0x0004080000001E7Full, 0x0000000000000000ull}}, 64, 0},
    {"x87", {{0x0000000000000080ull, 0x0000000000000000ull}}, 64, 0},
    {"mmx", {{0x0000000000000100ull, 0x0000000000000000ull}}, 64, 0},
    {"cx8", {{0x000008000000023Full, 0x0000000000000000ull}}, 64, 0},
    {"cx16", {{0x000008000000063Full, 0x0000000000000000ull}}, 64, 0},
    {"sse", {{0x0004080000000E3Full, 0x0000000000000000ull}}, 64, 0},
    {"sse2", {{0x0004080000001E3Full, 0x0000000000000000ull}}, 64, 0},
    {"sse3", {{0x0004080000003E3Full, 0x0000000000000000ull}}, 64, 0},
    {"ssse3", {{0x0004080000007E3Full, 0x0000000000000000ull}}, 64, 0},
    {"sse41", {{0x000408000000FE3Full, 0x0000000000000000ull}}, 64, 0},
    {"sse42", {{0x000408000001FE3Full, 0x0000000000000000ull}}, 64, 0},
    {"rdtscp", {{0x000408000003FE3Full, 0x0000000000000000ull}}, 64, 0},
    {"popcnt", {{0x000408000007FE3Full, 0x0000000000000000ull}}, 64, 0},
    {"movbe", {{0x00040800000FFE3Full, 0x0000000000000000ull}}, 64, 0},
    {"abm", {{0x00040800001FFE3Full, 0x0000000000000000ull}}, 64, 0},
    {"avx", {{0x00040800003FFE3Full, 0x0000000000000000ull}}, 64, 0},
    {"xsave", {{0x00040800007FFE3Full, 0x0000000000000000ull}}, 64, 0},
    {"rdrand", {{0x0004080000FFFE3Full, 0x0000000000000000ull}}, 64, 0},
    {"bmi1", {{0x0004080001FFFE3Full, 0x0000000000000000ull}}, 64, 0},
    {"avx2", {{0x0004080003FFFE3Full, 0x0000000000000000ull}}, 64, 0},
    {"avx512f", {{0x0004080007FFFE3Full, 0x0000000000000000ull}}, 64, 0},
    {"amd3dnow", {{0x0000000008000100ull, 0x0000000000000000ull}}, 64, 0},
    {"sse4a", {{0x0004080010003E3Full, 0x0000000000000000ull}}, 64, 0},
    {"fma", {{0x00040800203FFE3Full, 0x0000000000000000ull}}, 64, 0},
    {"fma4", {{0x00040800403FFE3Full, 0x0000000000000000ull}}, 64, 0},
    {"f16c", {{0x00040800803FFE3Full, 0x0000000000000000ull}}, 64, 0},
    {"bmi2", {{0x0004080101FFFE3Full, 0x0000000000000000ull}}, 64, 0},
    {"aes", {{0x000408020001FE3Full, 0x0000000000000000ull}}, 64, 0},
    {"rdseed", {{0x0004080403FFFE3Full, 0x0000000000000000ull}}, 64, 0},
    {"pku", {{0x0004080C03FFFE3Full, 0x0000000000000000ull}}, 64, 0},
    {"avx512cd", {{0x0004081007FFFE3Full, 0x0000000000000000ull}}, 64, 0},
    {"avx512bw", {{0x0004082007FFFE3Full, 0x0000000000000000ull}}, 64, 0},
    {"avx512dq", {{0x0004084007FFFE3Full, 0x0000000000000000ull}}, 64, 0},
    {"avx512vl", {{0x0004088007FFFE3Full, 0x0000000000000000ull}}, 64, 0},
    {"avx512er", {{0x0004090007FFFE3Full, 0x0000000000000000ull}}, 64, 0},
    {"avx512pf", {{0x00040A0007FFFE3Full, 0x0000000000000000ull}}, 64, 0},
    {"vaes", {{0x00040C02003FFE3Full, 0x0000000000000000ull}}, 64, 0},
    {"i80186", {{0x0000080000000001ull, 0x0000000000000000ull}}, 64, 0},
    {"pclmul", {{0x000418020001FE3Full, 0x0000000000000000ull}}, 64, 0},
    {"sha", {{0x000428020001FE3Full, 0x0000000000000000ull}}, 64, 0},
    {"adx", {{0x0004480001FFFE3Full, 0x0000000000000000ull}}, 64, 0},
    {"fsgsbase", {{0x0004880000001E7Full, 0x0000000000000000ull}}, 64, 0},
    {"vmx", {{0x0005080000001E7Full, 0x0000000000000000ull}}, 64, 0},
    {"cet", {{0x0006080000001E7Full, 0x0000000000000000ull}}, 64, 0},
    {"fxsr", {{0x000408000000023Full, 0x0000000000000000ull}}, 64, 0},
    {"avx512ifma", {{0x000C080007FFFE3Full, 0x0000000000000000ull}}, 64, 0},
    {"avx512vbmi", {{0x0014082007FFFE3Full, 0x0000000000000000ull}}, 64, 0},
    {"avx512vp2intersect", {{0x0024080007FFFE3Full, 0x0000000000000000ull}}, 64, 0},
    {"prefetchw", {{0x0040000000000000ull, 0x0000000000000000ull}}, 64, 0},
    {"prefetchwt1", {{0x0084080007FFFE3Full, 0x0000000000000000ull}}, 64, 0},
    {"gfni", {{0x01040800003FFE3Full, 0x0000000000000000ull}}, 64, 0},
    {"vpclmulqdq", {{0x02041802003FFE3Full, 0x0000000000000000ull}}, 64, 0},
    {"rdpid", {{0x0400000000000000ull, 0x0000000000000000ull}}, 64, 0},
    {"cldemote", {{0x0800000000000000ull, 0x0000000000000000ull}}, 64, 0},
    {"movdir", {{0x1000000000000000ull, 0x0000000000000000ull}}, 64, 0},
    {"ptwrite", {{0x2000000000000000ull, 0x0000000000000000ull}}, 64, 0},
    {"uintr", {{0x4000000000000000ull, 0x0000000000000000ull}}, 64, 0},
    {"waitpkg", {{0x8000000000000000ull, 0x0000000000000000ull}}, 64, 0},
    {"lkgs", {{0x0000000000000000ull, 0x0000000000000001ull}}, 64, 0},
    {"avx512vbmi2", {{0x0004082007FFFE3Full, 0x0000000000000002ull}}, 64, 0},
    {"avx512bitalg", {{0x0004082007FFFE3Full, 0x0000000000000004ull}}, 64, 0},
    {"avx512vpopcntdq", {{0x0004080007FFFE3Full, 0x0000000000000008ull}}, 64, 0},
    {"avx512vnni", {{0x0004080007FFFE3Full, 0x0000000000000010ull}}, 64, 0},
    {"enqcmd", {{0x0000000000000000ull, 0x0000000000000020ull}}, 64, 0},
    {"avx512fp16", {{0x0004082007FFFE3Full, 0x0000000000000040ull}}, 64, 0},
    {"avx512bf16", {{0x0004080007FFFE3Full, 0x0000000000000080ull}}, 64, 0},
    {"avx10-1", {{0x0004088007FFFE3Full, 0x0000000000000100ull}}, 64, 0},
    {"avx10-2", {{0x0004088007FFFE3Full, 0x0000000000000300ull}}, 64, 0},
    {"avxneconvert", {{0x00040800003FFE3Full, 0x0000000000000400ull}}, 64, 0},
    {"avx10vnniint8", {{0x0004088007FFFE3Full, 0x0000000000000B00ull}}, 64, 0},
    {"avx10vnniint16", {{0x0004088007FFFE3Full, 0x0000000000001300ull}}, 64, 0},
    {"prefetchi", {{0x0000000000000000ull, 0x0000000000002000ull}}, 64, 0},
    {"movrs", {{0x0000000000000000ull, 0x0000000000004000ull}}, 64, 0},
    {"avxvnni", {{0x00040800003FFE3Full, 0x0000000000008000ull}}, 64, 0},
    {"avxvnniint8", {{0x00040800003FFE3Full, 0x0000000000010000ull}}, 64, 0},
    {"avxvnniint16", {{0x00040800003FFE3Full, 0x0000000000020000ull}}, 64, 0},
    {"tbm", {{0x0000000000000000ull, 0x0000000000040000ull}}, 64, 0},
    {"lwp", {{0x0000000000000000ull, 0x0000000000080000ull}}, 64, 0},
    {"xop", {{0x0000000000000000ull, 0x0000000000100000ull}}, 64, 0},
    {"kl", {{0x0000000000000000ull, 0x0000000000200000ull}}, 64, 0},
    {"aeskle", {{0x0000000000000000ull, 0x0000000000600000ull}}, 64, 0},
    {"widekl", {{0x0000000000000000ull, 0x0000000000E00000ull}}, 64, 0},
    {"amx-tile", {{0x0000000000000000ull, 0x0000000001000000ull}}, 64, 0},
    {"amx-int8", {{0x0000000000000000ull, 0x0000000003000000ull}}, 64, 0},
    {"amx-bf16", {{0x0000000000000000ull, 0x0000000005000000ull}}, 64, 0},
    {"amx-fp16", {{0x0000000000000000ull, 0x0000000009000000ull}}, 64, 0},
    {"amx-fp8", {{0x0000000000000000ull, 0x0000000011000000ull}}, 64, 0},
    {"amx-transpose", {{0x0000000000000000ull, 0x0000000021000000ull}}, 64, 0},
    {"amx-movrs", {{0x0000000000000000ull, 0x0000000041000000ull}}, 64, 0},
    {"amx-complex", {{0x0000000000000000ull, 0x0000000081000000ull}}, 64, 0},
    {"amx-tf32", {{0x0000000000000000ull, 0x0000000101000000ull}}, 64, 0},
    {"amx-avx512", {{0x0004080007FFFE3Full, 0x0000000201000000ull}}, 64, 0},
    {"sha512", {{0x00040800003FFE3Full, 0x0000000400000000ull}}, 64, 0},
    {"sm3", {{0x00040800003FFE3Full, 0x0000000800000000ull}}, 64, 0},
    {"sm4", {{0x00040800003FFE3Full, 0x0000001000000000ull}}, 64, 0},
    {"rao-int", {{0x000008000000003Full, 0x0000002000000000ull}}, 64, 0},
    {"avx512bmm", {{0x0004088007FFFE3Full, 0x0000004000000000ull}}, 64, 0},
    {"apx", {{0x0004080000001E7Full, 0x0000008000000000ull}}, 64, 0},
    {"avx5124fmaps", {{0x0004080007FFFE3Full, 0x0000010000000000ull}}, 64, 0},
    {"avx5124vnniw", {{0x0004080007FFFE3Full, 0x0000020000000000ull}}, 64, 0},
    {"invpcid", {{0x0004080000001E7Full, 0x0000040000000000ull}}, 64, 0},
    {"serialize", {{0x0004080000001E7Full, 0x0000080000000000ull}}, 64, 0},
    {"wbnoinvd", {{0x0004080000001E7Full, 0x0000100000000000ull}}, 64, 0},
    {"svm", {{0x0004080000001E7Full, 0x0000200000000000ull}}, 64, 0},
    {"sgx", {{0x0004080000001E7Full, 0x0000400000000000ull}}, 64, 0},
    {"sev", {{0x0004080000001E7Full, 0x0000A00000000000ull}}, 64, 0},
    {"clzero", {{0x0004080000001E7Full, 0x0001000000000000ull}}, 64, 0},
    {"monitorx", {{0x0004080000001E7Full, 0x0002000000000000ull}}, 64, 0},
    {"rdpru", {{0x0004080000001E7Full, 0x0004000000000000ull}}, 64, 0},
};

/* 寄存器表（数据源：tools/regs.dat），按声明顺序排列；
 * 按名字查找走 REG_NAME_ORDER 的二分（ADR-0029），不扫描本表。 */
const RegDef REGS[REGS_COUNT] = {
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
const uint16_t REG_NAME_ORDER[REGS_COUNT] = {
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

char cpu_fold(char c) {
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
