/* 自动生成文件，请勿手工编辑。
 * 生成器：tools/gen_insn_tables.py（数据源：tools/insns.dat）
 * 重新生成：python tools/gen_insn_tables.py
 *
 * 指令模式数据库：每条指令的每个操作数形式对应一行模式，由
 * lang_asm.c 中的模式引擎匹配并编码。新增或调整指令形式时只需
 * 修改 tools/insns.dat 并重新运行生成器。
 */
#ifndef TATUM_LANG_INSN_TABLES_H
#define TATUM_LANG_INSN_TABLES_H

#include "lang_cpu_tables.h"

/* 操作数类型词：与 tools/insns.dat 中的词汇一一对应。 */
enum {
    INSN_OP_VX,       /* vx：xmm/ymm；同一形式内所有 vx 等宽 */
    INSN_OP_VX_MEM,   /* vx/mvx：等宽向量寄存器，或内存 */
    INSN_OP_MEM_VX,   /* mvx：仅内存，宽度随形式的向量宽度 */
    INSN_OP_XMM,      /* xmm：固定 xmm 寄存器 */
    INSN_OP_YMM,      /* ymm：固定 ymm 寄存器 */
    INSN_OP_XMM_M16,  /* xmm/m16：xmm 或 16 位内存 */
    INSN_OP_XMM_M32,  /* xmm/m32：xmm 或 32 位内存 */
    INSN_OP_XMM_M64,  /* xmm/m64：xmm 或 64 位内存 */
    INSN_OP_XMM_M128, /* xmm/m128：xmm 或 128 位内存 */
    INSN_OP_YMM_M256, /* ymm/m256：ymm 或 256 位内存 */
    INSN_OP_M32,      /* m32：仅 32 位内存，宽度前缀可省略 */
    INSN_OP_M64,      /* m64：仅 64 位内存，宽度前缀可省略 */
    INSN_OP_M32_REQ,  /* m32!：仅 32 位内存，必须写宽度前缀 */
    INSN_OP_M64_REQ,  /* m64!：仅 64 位内存，必须写宽度前缀 */
    INSN_OP_R32,      /* r32：32 位通用寄存器 */
    INSN_OP_R64,      /* r64：64 位通用寄存器 */
    INSN_OP_R32_M32,  /* r32/m32：32 位通用寄存器或 32 位内存 */
    INSN_OP_R64_M64,  /* r64/m64：64 位通用寄存器或 64 位内存 */
    INSN_OP_IMM8,     /* imm8：8 位立即数（值域在编码阶段检查） */
};

typedef struct {
    unsigned char nops;
    unsigned char ops[4]; /* INSN_OP_* */
    unsigned char pp;     /* 0=NP、1=66、2=F3、3=F2 */
    unsigned char map;    /* 1=0F、2=0F38、3=0F3A */
    unsigned char opc;    /* map 后的操作码字节 */
    unsigned char role;   /* 0=vvvv 保留、1=NDS（vvvv=op1）、2=NDD（vvvv=op0） */
    unsigned char ext;    /* ModRM.reg 组扩展；0xFF 表示 /r（reg=第一操作数） */
    unsigned char ib;     /* 非 0：末尾追加 imm8 */
    unsigned char w;      /* VEX.W */
    unsigned char l;      /* 0xFF=随操作数，0/1=强制 VEX.L */
    unsigned char store;  /* 非 0：存储形式（reg=最后操作数，rm=第一操作数） */
} InsnForm;

typedef struct {
    const char    *mn;
    unsigned       feat;       /* CPU_FEAT_*；0 表示不限制 */
    unsigned short first_form; /* 该助记符在 INSN_FORMS 中的起始下标 */
    unsigned char  n_forms;
} InsnDef;

static const InsnForm INSN_FORMS[] = {
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0xFC, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpaddb */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0xFD, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpaddw */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0xFE, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpaddd */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0xD4, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpaddq */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0xF8, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpsubb */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0xF9, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpsubw */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0xFA, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpsubd */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0xFB, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpsubq */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0xEC, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpaddsb */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0xED, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpaddsw */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0xDC, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpaddusb */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0xDD, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpaddusw */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0xE8, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpsubsb */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0xE9, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpsubsw */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0xD8, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpsubusb */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0xD9, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpsubusw */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0xDB, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpand */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0xDF, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpandn */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0xEB, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpor */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0xEF, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpxor */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0x74, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpcmpeqb */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0x75, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpcmpeqw */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0x76, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpcmpeqd */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0x64, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpcmpgtb */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0x65, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpcmpgtw */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0x66, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpcmpgtd */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0xDA, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpminub */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0xDE, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpmaxub */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0xEA, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpminsw */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0xEE, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpmaxsw */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0xE0, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpavgb */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0xE3, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpavgw */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0xD5, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpmullw */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0xE5, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpmulhw */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0xE4, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpmulhuw */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0xF4, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpmuludq */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0xF5, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpmaddwd */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0xF6, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpsadbw */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0x60, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpunpcklbw */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0x61, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpunpcklwd */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0x62, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpunpckldq */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0x6C, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpunpcklqdq */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0x68, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpunpckhbw */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0x69, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpunpckhwd */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0x6A, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpunpckhdq */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0x6D, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpunpckhqdq */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0x63, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpacksswb */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0x6B, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpackssdw */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0x67, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpackuswb */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 2, 0x01, 1, 0xFF, 0, 0, 0xFF, 0}, /* vphaddw */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 2, 0x02, 1, 0xFF, 0, 0, 0xFF, 0}, /* vphaddd */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 2, 0x03, 1, 0xFF, 0, 0, 0xFF, 0}, /* vphaddsw */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 2, 0x05, 1, 0xFF, 0, 0, 0xFF, 0}, /* vphsubw */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 2, 0x06, 1, 0xFF, 0, 0, 0xFF, 0}, /* vphsubd */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 2, 0x07, 1, 0xFF, 0, 0, 0xFF, 0}, /* vphsubsw */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 2, 0x04, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpmaddubsw */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 2, 0x08, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpsignb */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 2, 0x09, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpsignw */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 2, 0x0A, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpsignd */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 2, 0x0B, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpmulhrsw */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 2, 0x00, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpshufb */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 2, 0x28, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpmuldq */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 2, 0x29, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpcmpeqq */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 2, 0x2B, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpackusdw */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 2, 0x38, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpminsb */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 2, 0x39, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpminsd */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 2, 0x3A, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpminuw */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 2, 0x3B, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpminud */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 2, 0x3C, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpmaxsb */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 2, 0x3D, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpmaxsd */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 2, 0x3E, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpmaxuw */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 2, 0x3F, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpmaxud */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 2, 0x40, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpmulld */
    {2, {INSN_OP_VX, INSN_OP_VX_MEM, 0, 0}, 1, 2, 0x1C, 0, 0xFF, 0, 0, 0xFF, 0}, /* vpabsb */
    {2, {INSN_OP_VX, INSN_OP_VX_MEM, 0, 0}, 1, 2, 0x1D, 0, 0xFF, 0, 0, 0xFF, 0}, /* vpabsw */
    {2, {INSN_OP_VX, INSN_OP_VX_MEM, 0, 0}, 1, 2, 0x1E, 0, 0xFF, 0, 0, 0xFF, 0}, /* vpabsd */
    {2, {INSN_OP_VX, INSN_OP_VX_MEM, 0, 0}, 1, 2, 0x17, 0, 0xFF, 0, 0, 0xFF, 0}, /* vptest */
    {2, {INSN_OP_VX, INSN_OP_VX_MEM, 0, 0}, 1, 2, 0x0E, 0, 0xFF, 0, 0, 0xFF, 0}, /* vtestps */
    {2, {INSN_OP_VX, INSN_OP_VX_MEM, 0, 0}, 1, 2, 0x0F, 0, 0xFF, 0, 0, 0xFF, 0}, /* vtestpd */
    {2, {INSN_OP_XMM, INSN_OP_XMM_M64, 0, 0}, 1, 2, 0x20, 0, 0xFF, 0, 0, 0xFF, 0}, /* vpmovsxbw */
    {2, {INSN_OP_YMM, INSN_OP_XMM_M128, 0, 0}, 1, 2, 0x20, 0, 0xFF, 0, 0, 0xFF, 0}, /* vpmovsxbw */
    {2, {INSN_OP_XMM, INSN_OP_XMM_M32, 0, 0}, 1, 2, 0x21, 0, 0xFF, 0, 0, 0xFF, 0}, /* vpmovsxbd */
    {2, {INSN_OP_YMM, INSN_OP_XMM_M128, 0, 0}, 1, 2, 0x21, 0, 0xFF, 0, 0, 0xFF, 0}, /* vpmovsxbd */
    {2, {INSN_OP_XMM, INSN_OP_XMM_M16, 0, 0}, 1, 2, 0x22, 0, 0xFF, 0, 0, 0xFF, 0}, /* vpmovsxbq */
    {2, {INSN_OP_YMM, INSN_OP_XMM_M128, 0, 0}, 1, 2, 0x22, 0, 0xFF, 0, 0, 0xFF, 0}, /* vpmovsxbq */
    {2, {INSN_OP_XMM, INSN_OP_XMM_M64, 0, 0}, 1, 2, 0x23, 0, 0xFF, 0, 0, 0xFF, 0}, /* vpmovsxwd */
    {2, {INSN_OP_YMM, INSN_OP_XMM_M128, 0, 0}, 1, 2, 0x23, 0, 0xFF, 0, 0, 0xFF, 0}, /* vpmovsxwd */
    {2, {INSN_OP_XMM, INSN_OP_XMM_M32, 0, 0}, 1, 2, 0x24, 0, 0xFF, 0, 0, 0xFF, 0}, /* vpmovsxwq */
    {2, {INSN_OP_YMM, INSN_OP_XMM_M128, 0, 0}, 1, 2, 0x24, 0, 0xFF, 0, 0, 0xFF, 0}, /* vpmovsxwq */
    {2, {INSN_OP_XMM, INSN_OP_XMM_M64, 0, 0}, 1, 2, 0x25, 0, 0xFF, 0, 0, 0xFF, 0}, /* vpmovsxdq */
    {2, {INSN_OP_YMM, INSN_OP_XMM_M128, 0, 0}, 1, 2, 0x25, 0, 0xFF, 0, 0, 0xFF, 0}, /* vpmovsxdq */
    {2, {INSN_OP_XMM, INSN_OP_XMM_M64, 0, 0}, 1, 2, 0x30, 0, 0xFF, 0, 0, 0xFF, 0}, /* vpmovzxbw */
    {2, {INSN_OP_YMM, INSN_OP_XMM_M128, 0, 0}, 1, 2, 0x30, 0, 0xFF, 0, 0, 0xFF, 0}, /* vpmovzxbw */
    {2, {INSN_OP_XMM, INSN_OP_XMM_M32, 0, 0}, 1, 2, 0x31, 0, 0xFF, 0, 0, 0xFF, 0}, /* vpmovzxbd */
    {2, {INSN_OP_YMM, INSN_OP_XMM_M128, 0, 0}, 1, 2, 0x31, 0, 0xFF, 0, 0, 0xFF, 0}, /* vpmovzxbd */
    {2, {INSN_OP_XMM, INSN_OP_XMM_M16, 0, 0}, 1, 2, 0x32, 0, 0xFF, 0, 0, 0xFF, 0}, /* vpmovzxbq */
    {2, {INSN_OP_YMM, INSN_OP_XMM_M128, 0, 0}, 1, 2, 0x32, 0, 0xFF, 0, 0, 0xFF, 0}, /* vpmovzxbq */
    {2, {INSN_OP_XMM, INSN_OP_XMM_M64, 0, 0}, 1, 2, 0x33, 0, 0xFF, 0, 0, 0xFF, 0}, /* vpmovzxwd */
    {2, {INSN_OP_YMM, INSN_OP_XMM_M128, 0, 0}, 1, 2, 0x33, 0, 0xFF, 0, 0, 0xFF, 0}, /* vpmovzxwd */
    {2, {INSN_OP_XMM, INSN_OP_XMM_M32, 0, 0}, 1, 2, 0x34, 0, 0xFF, 0, 0, 0xFF, 0}, /* vpmovzxwq */
    {2, {INSN_OP_YMM, INSN_OP_XMM_M128, 0, 0}, 1, 2, 0x34, 0, 0xFF, 0, 0, 0xFF, 0}, /* vpmovzxwq */
    {2, {INSN_OP_XMM, INSN_OP_XMM_M64, 0, 0}, 1, 2, 0x35, 0, 0xFF, 0, 0, 0xFF, 0}, /* vpmovzxdq */
    {2, {INSN_OP_YMM, INSN_OP_XMM_M128, 0, 0}, 1, 2, 0x35, 0, 0xFF, 0, 0, 0xFF, 0}, /* vpmovzxdq */
    {3, {INSN_OP_VX, INSN_OP_VX_MEM, INSN_OP_IMM8, 0}, 1, 1, 0x70, 0, 0xFF, 1, 0, 0xFF, 0}, /* vpshufd */
    {3, {INSN_OP_VX, INSN_OP_VX_MEM, INSN_OP_IMM8, 0}, 3, 1, 0x70, 0, 0xFF, 1, 0, 0xFF, 0}, /* vpshuflw */
    {3, {INSN_OP_VX, INSN_OP_VX_MEM, INSN_OP_IMM8, 0}, 2, 1, 0x70, 0, 0xFF, 1, 0, 0xFF, 0}, /* vpshufhw */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_XMM_M128, 0}, 1, 1, 0xF1, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpsllw */
    {3, {INSN_OP_VX, INSN_OP_VX_MEM, INSN_OP_IMM8, 0}, 1, 1, 0x71, 2, 0x06, 1, 0, 0xFF, 0}, /* vpsllw */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_XMM_M128, 0}, 1, 1, 0xF2, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpslld */
    {3, {INSN_OP_VX, INSN_OP_VX_MEM, INSN_OP_IMM8, 0}, 1, 1, 0x72, 2, 0x06, 1, 0, 0xFF, 0}, /* vpslld */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_XMM_M128, 0}, 1, 1, 0xF3, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpsllq */
    {3, {INSN_OP_VX, INSN_OP_VX_MEM, INSN_OP_IMM8, 0}, 1, 1, 0x73, 2, 0x06, 1, 0, 0xFF, 0}, /* vpsllq */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_XMM_M128, 0}, 1, 1, 0xD1, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpsrlw */
    {3, {INSN_OP_VX, INSN_OP_VX_MEM, INSN_OP_IMM8, 0}, 1, 1, 0x71, 2, 0x02, 1, 0, 0xFF, 0}, /* vpsrlw */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_XMM_M128, 0}, 1, 1, 0xD2, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpsrld */
    {3, {INSN_OP_VX, INSN_OP_VX_MEM, INSN_OP_IMM8, 0}, 1, 1, 0x72, 2, 0x02, 1, 0, 0xFF, 0}, /* vpsrld */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_XMM_M128, 0}, 1, 1, 0xD3, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpsrlq */
    {3, {INSN_OP_VX, INSN_OP_VX_MEM, INSN_OP_IMM8, 0}, 1, 1, 0x73, 2, 0x02, 1, 0, 0xFF, 0}, /* vpsrlq */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_XMM_M128, 0}, 1, 1, 0xE1, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpsraw */
    {3, {INSN_OP_VX, INSN_OP_VX_MEM, INSN_OP_IMM8, 0}, 1, 1, 0x71, 2, 0x04, 1, 0, 0xFF, 0}, /* vpsraw */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_XMM_M128, 0}, 1, 1, 0xE2, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpsrad */
    {3, {INSN_OP_VX, INSN_OP_VX_MEM, INSN_OP_IMM8, 0}, 1, 1, 0x72, 2, 0x04, 1, 0, 0xFF, 0}, /* vpsrad */
    {3, {INSN_OP_VX, INSN_OP_VX_MEM, INSN_OP_IMM8, 0}, 1, 1, 0x73, 2, 0x07, 1, 0, 0xFF, 0}, /* vpslldq */
    {3, {INSN_OP_VX, INSN_OP_VX_MEM, INSN_OP_IMM8, 0}, 1, 1, 0x73, 2, 0x03, 1, 0, 0xFF, 0}, /* vpsrldq */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 0, 1, 0x58, 1, 0xFF, 0, 0, 0xFF, 0}, /* vaddps */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0x58, 1, 0xFF, 0, 0, 0xFF, 0}, /* vaddpd */
    {3, {INSN_OP_XMM, INSN_OP_XMM, INSN_OP_XMM_M32, 0}, 2, 1, 0x58, 1, 0xFF, 0, 0, 0xFF, 0}, /* vaddss */
    {3, {INSN_OP_XMM, INSN_OP_XMM, INSN_OP_XMM_M64, 0}, 3, 1, 0x58, 1, 0xFF, 0, 0, 0xFF, 0}, /* vaddsd */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 0, 1, 0x5C, 1, 0xFF, 0, 0, 0xFF, 0}, /* vsubps */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0x5C, 1, 0xFF, 0, 0, 0xFF, 0}, /* vsubpd */
    {3, {INSN_OP_XMM, INSN_OP_XMM, INSN_OP_XMM_M32, 0}, 2, 1, 0x5C, 1, 0xFF, 0, 0, 0xFF, 0}, /* vsubss */
    {3, {INSN_OP_XMM, INSN_OP_XMM, INSN_OP_XMM_M64, 0}, 3, 1, 0x5C, 1, 0xFF, 0, 0, 0xFF, 0}, /* vsubsd */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 0, 1, 0x59, 1, 0xFF, 0, 0, 0xFF, 0}, /* vmulps */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0x59, 1, 0xFF, 0, 0, 0xFF, 0}, /* vmulpd */
    {3, {INSN_OP_XMM, INSN_OP_XMM, INSN_OP_XMM_M32, 0}, 2, 1, 0x59, 1, 0xFF, 0, 0, 0xFF, 0}, /* vmulss */
    {3, {INSN_OP_XMM, INSN_OP_XMM, INSN_OP_XMM_M64, 0}, 3, 1, 0x59, 1, 0xFF, 0, 0, 0xFF, 0}, /* vmulsd */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 0, 1, 0x5E, 1, 0xFF, 0, 0, 0xFF, 0}, /* vdivps */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0x5E, 1, 0xFF, 0, 0, 0xFF, 0}, /* vdivpd */
    {3, {INSN_OP_XMM, INSN_OP_XMM, INSN_OP_XMM_M32, 0}, 2, 1, 0x5E, 1, 0xFF, 0, 0, 0xFF, 0}, /* vdivss */
    {3, {INSN_OP_XMM, INSN_OP_XMM, INSN_OP_XMM_M64, 0}, 3, 1, 0x5E, 1, 0xFF, 0, 0, 0xFF, 0}, /* vdivsd */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 0, 1, 0x5D, 1, 0xFF, 0, 0, 0xFF, 0}, /* vminps */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0x5D, 1, 0xFF, 0, 0, 0xFF, 0}, /* vminpd */
    {3, {INSN_OP_XMM, INSN_OP_XMM, INSN_OP_XMM_M32, 0}, 2, 1, 0x5D, 1, 0xFF, 0, 0, 0xFF, 0}, /* vminss */
    {3, {INSN_OP_XMM, INSN_OP_XMM, INSN_OP_XMM_M64, 0}, 3, 1, 0x5D, 1, 0xFF, 0, 0, 0xFF, 0}, /* vminsd */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 0, 1, 0x5F, 1, 0xFF, 0, 0, 0xFF, 0}, /* vmaxps */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0x5F, 1, 0xFF, 0, 0, 0xFF, 0}, /* vmaxpd */
    {3, {INSN_OP_XMM, INSN_OP_XMM, INSN_OP_XMM_M32, 0}, 2, 1, 0x5F, 1, 0xFF, 0, 0, 0xFF, 0}, /* vmaxss */
    {3, {INSN_OP_XMM, INSN_OP_XMM, INSN_OP_XMM_M64, 0}, 3, 1, 0x5F, 1, 0xFF, 0, 0, 0xFF, 0}, /* vmaxsd */
    {2, {INSN_OP_VX, INSN_OP_VX_MEM, 0, 0}, 0, 1, 0x51, 0, 0xFF, 0, 0, 0xFF, 0}, /* vsqrtps */
    {2, {INSN_OP_VX, INSN_OP_VX_MEM, 0, 0}, 1, 1, 0x51, 0, 0xFF, 0, 0, 0xFF, 0}, /* vsqrtpd */
    {3, {INSN_OP_XMM, INSN_OP_XMM, INSN_OP_XMM_M32, 0}, 2, 1, 0x51, 1, 0xFF, 0, 0, 0xFF, 0}, /* vsqrtss */
    {3, {INSN_OP_XMM, INSN_OP_XMM, INSN_OP_XMM_M64, 0}, 3, 1, 0x51, 1, 0xFF, 0, 0, 0xFF, 0}, /* vsqrtsd */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 0, 1, 0x54, 1, 0xFF, 0, 0, 0xFF, 0}, /* vandps */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0x54, 1, 0xFF, 0, 0, 0xFF, 0}, /* vandpd */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 0, 1, 0x55, 1, 0xFF, 0, 0, 0xFF, 0}, /* vandnps */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0x55, 1, 0xFF, 0, 0, 0xFF, 0}, /* vandnpd */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 0, 1, 0x56, 1, 0xFF, 0, 0, 0xFF, 0}, /* vorps */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0x56, 1, 0xFF, 0, 0, 0xFF, 0}, /* vorpd */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 0, 1, 0x57, 1, 0xFF, 0, 0, 0xFF, 0}, /* vxorps */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0x57, 1, 0xFF, 0, 0, 0xFF, 0}, /* vxorpd */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 3, 1, 0xD0, 1, 0xFF, 0, 0, 0xFF, 0}, /* vaddsubps */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0xD0, 1, 0xFF, 0, 0, 0xFF, 0}, /* vaddsubpd */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 3, 1, 0x7C, 1, 0xFF, 0, 0, 0xFF, 0}, /* vhaddps */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0x7C, 1, 0xFF, 0, 0, 0xFF, 0}, /* vhaddpd */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 3, 1, 0x7D, 1, 0xFF, 0, 0, 0xFF, 0}, /* vhsubps */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0x7D, 1, 0xFF, 0, 0, 0xFF, 0}, /* vhsubpd */
    {3, {INSN_OP_XMM, INSN_OP_XMM, INSN_OP_XMM_M32, 0}, 2, 1, 0x5A, 1, 0xFF, 0, 0, 0xFF, 0}, /* vcvtss2sd */
    {3, {INSN_OP_XMM, INSN_OP_XMM, INSN_OP_XMM_M64, 0}, 3, 1, 0x5A, 1, 0xFF, 0, 0, 0xFF, 0}, /* vcvtsd2ss */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 0, 1, 0x14, 1, 0xFF, 0, 0, 0xFF, 0}, /* vunpcklps */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 0, 1, 0x15, 1, 0xFF, 0, 0, 0xFF, 0}, /* vunpckhps */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0x14, 1, 0xFF, 0, 0, 0xFF, 0}, /* vunpcklpd */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 1, 0x15, 1, 0xFF, 0, 0, 0xFF, 0}, /* vunpckhpd */
    {2, {INSN_OP_VX, INSN_OP_VX_MEM, 0, 0}, 0, 1, 0x28, 0, 0xFF, 0, 0, 0xFF, 0}, /* vmovaps */
    {2, {INSN_OP_MEM_VX, INSN_OP_VX, 0, 0}, 0, 1, 0x29, 0, 0x00, 0, 0, 0xFF, 1}, /* vmovaps */
    {2, {INSN_OP_VX, INSN_OP_VX_MEM, 0, 0}, 1, 1, 0x28, 0, 0xFF, 0, 0, 0xFF, 0}, /* vmovapd */
    {2, {INSN_OP_MEM_VX, INSN_OP_VX, 0, 0}, 1, 1, 0x29, 0, 0x00, 0, 0, 0xFF, 1}, /* vmovapd */
    {2, {INSN_OP_VX, INSN_OP_VX_MEM, 0, 0}, 0, 1, 0x10, 0, 0xFF, 0, 0, 0xFF, 0}, /* vmovups */
    {2, {INSN_OP_MEM_VX, INSN_OP_VX, 0, 0}, 0, 1, 0x11, 0, 0x00, 0, 0, 0xFF, 1}, /* vmovups */
    {2, {INSN_OP_VX, INSN_OP_VX_MEM, 0, 0}, 1, 1, 0x10, 0, 0xFF, 0, 0, 0xFF, 0}, /* vmovupd */
    {2, {INSN_OP_MEM_VX, INSN_OP_VX, 0, 0}, 1, 1, 0x11, 0, 0x00, 0, 0, 0xFF, 1}, /* vmovupd */
    {2, {INSN_OP_VX, INSN_OP_VX_MEM, 0, 0}, 1, 1, 0x6F, 0, 0xFF, 0, 0, 0xFF, 0}, /* vmovdqa */
    {2, {INSN_OP_MEM_VX, INSN_OP_VX, 0, 0}, 1, 1, 0x7F, 0, 0x00, 0, 0, 0xFF, 1}, /* vmovdqa */
    {2, {INSN_OP_VX, INSN_OP_VX_MEM, 0, 0}, 2, 1, 0x6F, 0, 0xFF, 0, 0, 0xFF, 0}, /* vmovdqu */
    {2, {INSN_OP_MEM_VX, INSN_OP_VX, 0, 0}, 2, 1, 0x7F, 0, 0x00, 0, 0, 0xFF, 1}, /* vmovdqu */
    {2, {INSN_OP_VX, INSN_OP_VX_MEM, 0, 0}, 3, 1, 0x12, 0, 0xFF, 0, 0, 0xFF, 0}, /* vmovddup */
    {2, {INSN_OP_VX, INSN_OP_VX_MEM, 0, 0}, 2, 1, 0x12, 0, 0xFF, 0, 0, 0xFF, 0}, /* vmovsldup */
    {2, {INSN_OP_VX, INSN_OP_VX_MEM, 0, 0}, 2, 1, 0x16, 0, 0xFF, 0, 0, 0xFF, 0}, /* vmovshdup */
    {3, {INSN_OP_XMM, INSN_OP_XMM, INSN_OP_XMM_M32, 0}, 2, 1, 0x10, 1, 0xFF, 0, 0, 0xFF, 0}, /* vmovss */
    {2, {INSN_OP_XMM, INSN_OP_XMM_M32, 0, 0}, 2, 1, 0x10, 0, 0xFF, 0, 0, 0xFF, 0}, /* vmovss */
    {2, {INSN_OP_M32, INSN_OP_XMM, 0, 0}, 2, 1, 0x11, 0, 0x00, 0, 0, 0xFF, 1}, /* vmovss */
    {3, {INSN_OP_XMM, INSN_OP_XMM, INSN_OP_XMM_M64, 0}, 3, 1, 0x10, 1, 0xFF, 0, 0, 0xFF, 0}, /* vmovsd */
    {2, {INSN_OP_XMM, INSN_OP_XMM_M64, 0, 0}, 3, 1, 0x10, 0, 0xFF, 0, 0, 0xFF, 0}, /* vmovsd */
    {2, {INSN_OP_M64, INSN_OP_XMM, 0, 0}, 3, 1, 0x11, 0, 0x00, 0, 0, 0xFF, 1}, /* vmovsd */
    {2, {INSN_OP_XMM, INSN_OP_R32_M32, 0, 0}, 1, 1, 0x6E, 0, 0xFF, 0, 0, 0xFF, 0}, /* vmovd */
    {2, {INSN_OP_R32_M32, INSN_OP_XMM, 0, 0}, 1, 1, 0x7E, 0, 0x00, 0, 0, 0xFF, 1}, /* vmovd */
    {2, {INSN_OP_XMM, INSN_OP_XMM, 0, 0}, 2, 1, 0x7E, 0, 0xFF, 0, 0, 0xFF, 0}, /* vmovq */
    {2, {INSN_OP_XMM, INSN_OP_R64_M64, 0, 0}, 1, 1, 0x6E, 0, 0xFF, 0, 1, 0xFF, 0}, /* vmovq */
    {2, {INSN_OP_R64_M64, INSN_OP_XMM, 0, 0}, 1, 1, 0x7E, 0, 0x00, 0, 1, 0xFF, 1}, /* vmovq */
    {2, {INSN_OP_MEM_VX, INSN_OP_VX, 0, 0}, 0, 1, 0x2B, 0, 0x00, 0, 0, 0xFF, 1}, /* vmovntps */
    {2, {INSN_OP_MEM_VX, INSN_OP_VX, 0, 0}, 1, 1, 0x2B, 0, 0x00, 0, 0, 0xFF, 1}, /* vmovntpd */
    {2, {INSN_OP_MEM_VX, INSN_OP_VX, 0, 0}, 1, 1, 0xE7, 0, 0x00, 0, 0, 0xFF, 1}, /* vmovntdq */
    {2, {INSN_OP_XMM, INSN_OP_XMM_M64, 0, 0}, 0, 1, 0x5A, 0, 0xFF, 0, 0, 0xFF, 0}, /* vcvtps2pd */
    {2, {INSN_OP_YMM, INSN_OP_XMM_M128, 0, 0}, 0, 1, 0x5A, 0, 0xFF, 0, 0, 0xFF, 0}, /* vcvtps2pd */
    {2, {INSN_OP_XMM, INSN_OP_XMM_M64, 0, 0}, 2, 1, 0xE6, 0, 0xFF, 0, 0, 0xFF, 0}, /* vcvtdq2pd */
    {2, {INSN_OP_YMM, INSN_OP_XMM_M128, 0, 0}, 2, 1, 0xE6, 0, 0xFF, 0, 0, 0xFF, 0}, /* vcvtdq2pd */
    {2, {INSN_OP_XMM, INSN_OP_XMM, 0, 0}, 1, 1, 0x5A, 0, 0xFF, 0, 0, 0xFF, 0}, /* vcvtpd2ps */
    {2, {INSN_OP_XMM, INSN_OP_YMM, 0, 0}, 1, 1, 0x5A, 0, 0xFF, 0, 0, 0x01, 0}, /* vcvtpd2ps */
    {2, {INSN_OP_XMM, INSN_OP_MEM_VX, 0, 0}, 1, 1, 0x5A, 0, 0xFF, 0, 0, 0x01, 0}, /* vcvtpd2ps */
    {2, {INSN_OP_XMM, INSN_OP_XMM, 0, 0}, 3, 1, 0xE6, 0, 0xFF, 0, 0, 0xFF, 0}, /* vcvtpd2dq */
    {2, {INSN_OP_XMM, INSN_OP_YMM, 0, 0}, 3, 1, 0xE6, 0, 0xFF, 0, 0, 0x01, 0}, /* vcvtpd2dq */
    {2, {INSN_OP_XMM, INSN_OP_MEM_VX, 0, 0}, 3, 1, 0xE6, 0, 0xFF, 0, 0, 0x01, 0}, /* vcvtpd2dq */
    {2, {INSN_OP_XMM, INSN_OP_XMM, 0, 0}, 1, 1, 0xE6, 0, 0xFF, 0, 0, 0xFF, 0}, /* vcvttpd2dq */
    {2, {INSN_OP_XMM, INSN_OP_YMM, 0, 0}, 1, 1, 0xE6, 0, 0xFF, 0, 0, 0x01, 0}, /* vcvttpd2dq */
    {2, {INSN_OP_XMM, INSN_OP_MEM_VX, 0, 0}, 1, 1, 0xE6, 0, 0xFF, 0, 0, 0x01, 0}, /* vcvttpd2dq */
    {2, {INSN_OP_VX, INSN_OP_VX_MEM, 0, 0}, 0, 1, 0x5B, 0, 0xFF, 0, 0, 0xFF, 0}, /* vcvtdq2ps */
    {2, {INSN_OP_VX, INSN_OP_VX_MEM, 0, 0}, 1, 1, 0x5B, 0, 0xFF, 0, 0, 0xFF, 0}, /* vcvtps2dq */
    {2, {INSN_OP_VX, INSN_OP_VX_MEM, 0, 0}, 2, 1, 0x5B, 0, 0xFF, 0, 0, 0xFF, 0}, /* vcvttps2dq */
    {2, {INSN_OP_R32, INSN_OP_XMM_M32, 0, 0}, 2, 1, 0x2D, 0, 0xFF, 0, 0, 0xFF, 0}, /* vcvtss2si */
    {2, {INSN_OP_R64, INSN_OP_XMM_M32, 0, 0}, 2, 1, 0x2D, 0, 0xFF, 0, 1, 0xFF, 0}, /* vcvtss2si */
    {2, {INSN_OP_R32, INSN_OP_XMM_M32, 0, 0}, 2, 1, 0x2C, 0, 0xFF, 0, 0, 0xFF, 0}, /* vcvttss2si */
    {2, {INSN_OP_R64, INSN_OP_XMM_M32, 0, 0}, 2, 1, 0x2C, 0, 0xFF, 0, 1, 0xFF, 0}, /* vcvttss2si */
    {2, {INSN_OP_R32, INSN_OP_XMM_M64, 0, 0}, 3, 1, 0x2D, 0, 0xFF, 0, 0, 0xFF, 0}, /* vcvtsd2si */
    {2, {INSN_OP_R64, INSN_OP_XMM_M64, 0, 0}, 3, 1, 0x2D, 0, 0xFF, 0, 1, 0xFF, 0}, /* vcvtsd2si */
    {2, {INSN_OP_R32, INSN_OP_XMM_M64, 0, 0}, 3, 1, 0x2C, 0, 0xFF, 0, 0, 0xFF, 0}, /* vcvttsd2si */
    {2, {INSN_OP_R64, INSN_OP_XMM_M64, 0, 0}, 3, 1, 0x2C, 0, 0xFF, 0, 1, 0xFF, 0}, /* vcvttsd2si */
    {3, {INSN_OP_XMM, INSN_OP_XMM, INSN_OP_M32_REQ, 0}, 2, 1, 0x2A, 1, 0xFF, 0, 0, 0xFF, 0}, /* vcvtsi2ss */
    {3, {INSN_OP_XMM, INSN_OP_XMM, INSN_OP_R32, 0}, 2, 1, 0x2A, 1, 0xFF, 0, 0, 0xFF, 0}, /* vcvtsi2ss */
    {3, {INSN_OP_XMM, INSN_OP_XMM, INSN_OP_M64_REQ, 0}, 2, 1, 0x2A, 1, 0xFF, 0, 1, 0xFF, 0}, /* vcvtsi2ss */
    {3, {INSN_OP_XMM, INSN_OP_XMM, INSN_OP_R64, 0}, 2, 1, 0x2A, 1, 0xFF, 0, 1, 0xFF, 0}, /* vcvtsi2ss */
    {3, {INSN_OP_XMM, INSN_OP_XMM, INSN_OP_M32_REQ, 0}, 3, 1, 0x2A, 1, 0xFF, 0, 0, 0xFF, 0}, /* vcvtsi2sd */
    {3, {INSN_OP_XMM, INSN_OP_XMM, INSN_OP_R32, 0}, 3, 1, 0x2A, 1, 0xFF, 0, 0, 0xFF, 0}, /* vcvtsi2sd */
    {3, {INSN_OP_XMM, INSN_OP_XMM, INSN_OP_M64_REQ, 0}, 3, 1, 0x2A, 1, 0xFF, 0, 1, 0xFF, 0}, /* vcvtsi2sd */
    {3, {INSN_OP_XMM, INSN_OP_XMM, INSN_OP_R64, 0}, 3, 1, 0x2A, 1, 0xFF, 0, 1, 0xFF, 0}, /* vcvtsi2sd */
    {2, {INSN_OP_XMM, INSN_OP_XMM_M32, 0, 0}, 0, 1, 0x2F, 0, 0xFF, 0, 0, 0xFF, 0}, /* vcomiss */
    {2, {INSN_OP_XMM, INSN_OP_XMM_M32, 0, 0}, 0, 1, 0x2E, 0, 0xFF, 0, 0, 0xFF, 0}, /* vucomiss */
    {2, {INSN_OP_XMM, INSN_OP_XMM_M64, 0, 0}, 1, 1, 0x2F, 0, 0xFF, 0, 0, 0xFF, 0}, /* vcomisd */
    {2, {INSN_OP_XMM, INSN_OP_XMM_M64, 0, 0}, 1, 1, 0x2E, 0, 0xFF, 0, 0, 0xFF, 0}, /* vucomisd */
    {4, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, INSN_OP_IMM8}, 0, 1, 0xC2, 1, 0xFF, 1, 0, 0xFF, 0}, /* vcmpps */
    {4, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, INSN_OP_IMM8}, 1, 1, 0xC2, 1, 0xFF, 1, 0, 0xFF, 0}, /* vcmppd */
    {4, {INSN_OP_XMM, INSN_OP_XMM, INSN_OP_XMM_M32, INSN_OP_IMM8}, 2, 1, 0xC2, 1, 0xFF, 1, 0, 0xFF, 0}, /* vcmpss */
    {4, {INSN_OP_XMM, INSN_OP_XMM, INSN_OP_XMM_M64, INSN_OP_IMM8}, 3, 1, 0xC2, 1, 0xFF, 1, 0, 0xFF, 0}, /* vcmpsd */
    {4, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, INSN_OP_IMM8}, 0, 1, 0xC6, 1, 0xFF, 1, 0, 0xFF, 0}, /* vshufps */
    {4, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, INSN_OP_IMM8}, 1, 1, 0xC6, 1, 0xFF, 1, 0, 0xFF, 0}, /* vshufpd */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_MEM_VX, 0}, 1, 2, 0x2C, 1, 0xFF, 0, 0, 0xFF, 0}, /* vmaskmovps */
    {3, {INSN_OP_MEM_VX, INSN_OP_VX, INSN_OP_VX, 0}, 1, 2, 0x2E, 1, 0x00, 0, 0, 0xFF, 1}, /* vmaskmovps */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_MEM_VX, 0}, 1, 2, 0x2D, 1, 0xFF, 0, 0, 0xFF, 0}, /* vmaskmovpd */
    {3, {INSN_OP_MEM_VX, INSN_OP_VX, INSN_OP_VX, 0}, 1, 2, 0x2F, 1, 0x00, 0, 0, 0xFF, 1}, /* vmaskmovpd */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_MEM_VX, 0}, 1, 2, 0x8C, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpmaskmovd */
    {3, {INSN_OP_MEM_VX, INSN_OP_VX, INSN_OP_VX, 0}, 1, 2, 0x8E, 1, 0x00, 0, 0, 0xFF, 1}, /* vpmaskmovd */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_MEM_VX, 0}, 1, 2, 0x8C, 1, 0xFF, 0, 1, 0xFF, 0}, /* vpmaskmovq */
    {3, {INSN_OP_MEM_VX, INSN_OP_VX, INSN_OP_VX, 0}, 1, 2, 0x8E, 1, 0x00, 0, 1, 0xFF, 1}, /* vpmaskmovq */
    {2, {INSN_OP_VX, INSN_OP_MEM_VX, 0, 0}, 3, 1, 0xF0, 0, 0xFF, 0, 0, 0xFF, 0}, /* vlddqu */
    {0, {0, 0, 0, 0}, 0, 1, 0x77, 0, 0x00, 0, 0, 0x00, 0}, /* vzeroupper */
    {0, {0, 0, 0, 0}, 0, 1, 0x77, 0, 0x00, 0, 0, 0x01, 0}, /* vzeroall */
    {2, {INSN_OP_R32, INSN_OP_VX, 0, 0}, 0, 1, 0x50, 0, 0xFF, 0, 0, 0xFF, 0}, /* vmovmskps */
    {2, {INSN_OP_R32, INSN_OP_VX, 0, 0}, 1, 1, 0x50, 0, 0xFF, 0, 0, 0xFF, 0}, /* vmovmskpd */
    {2, {INSN_OP_VX, INSN_OP_XMM_M32, 0, 0}, 1, 2, 0x18, 0, 0xFF, 0, 0, 0xFF, 0}, /* vbroadcastss */
    {2, {INSN_OP_YMM, INSN_OP_XMM_M64, 0, 0}, 1, 2, 0x19, 0, 0xFF, 0, 0, 0xFF, 0}, /* vbroadcastsd */
    {4, {INSN_OP_YMM, INSN_OP_YMM, INSN_OP_XMM_M128, INSN_OP_IMM8}, 1, 3, 0x18, 1, 0xFF, 1, 0, 0xFF, 0}, /* vinsertf128 */
    {4, {INSN_OP_YMM, INSN_OP_YMM, INSN_OP_XMM_M128, INSN_OP_IMM8}, 1, 3, 0x38, 1, 0xFF, 1, 0, 0xFF, 0}, /* vinserti128 */
    {3, {INSN_OP_XMM_M128, INSN_OP_YMM, INSN_OP_IMM8, 0}, 1, 3, 0x19, 0, 0x00, 1, 0, 0xFF, 1}, /* vextractf128 */
    {3, {INSN_OP_XMM_M128, INSN_OP_YMM, INSN_OP_IMM8, 0}, 1, 3, 0x39, 0, 0x00, 1, 0, 0xFF, 1}, /* vextracti128 */
    {4, {INSN_OP_YMM, INSN_OP_YMM, INSN_OP_YMM_M256, INSN_OP_IMM8}, 1, 3, 0x06, 1, 0xFF, 1, 0, 0xFF, 0}, /* vperm2f128 */
    {4, {INSN_OP_YMM, INSN_OP_YMM, INSN_OP_YMM_M256, INSN_OP_IMM8}, 1, 3, 0x46, 1, 0xFF, 1, 0, 0xFF, 0}, /* vperm2i128 */
    {3, {INSN_OP_VX, INSN_OP_VX_MEM, INSN_OP_IMM8, 0}, 1, 3, 0x04, 0, 0xFF, 1, 0, 0xFF, 0}, /* vpermilps */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 2, 0x0C, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpermilps */
    {3, {INSN_OP_VX, INSN_OP_VX_MEM, INSN_OP_IMM8, 0}, 1, 3, 0x05, 0, 0xFF, 1, 0, 0xFF, 0}, /* vpermilpd */
    {3, {INSN_OP_VX, INSN_OP_VX, INSN_OP_VX_MEM, 0}, 1, 2, 0x0D, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpermilpd */
    {3, {INSN_OP_YMM, INSN_OP_YMM, INSN_OP_YMM_M256, 0}, 1, 2, 0x16, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpermps */
    {3, {INSN_OP_YMM, INSN_OP_YMM, INSN_OP_YMM_M256, 0}, 1, 2, 0x36, 1, 0xFF, 0, 0, 0xFF, 0}, /* vpermd */
    {3, {INSN_OP_YMM, INSN_OP_YMM_M256, INSN_OP_IMM8, 0}, 1, 3, 0x00, 0, 0xFF, 1, 1, 0xFF, 0}, /* vpermq */
    {3, {INSN_OP_YMM, INSN_OP_YMM_M256, INSN_OP_IMM8, 0}, 1, 3, 0x01, 0, 0xFF, 1, 1, 0xFF, 0}, /* vpermpd */
};

static const InsnDef INSN_DEFS[] = {
    {"vpaddb", CPU_FEAT_AVX2, 0, 1},
    {"vpaddw", CPU_FEAT_AVX2, 1, 1},
    {"vpaddd", CPU_FEAT_AVX2, 2, 1},
    {"vpaddq", CPU_FEAT_AVX2, 3, 1},
    {"vpsubb", CPU_FEAT_AVX2, 4, 1},
    {"vpsubw", CPU_FEAT_AVX2, 5, 1},
    {"vpsubd", CPU_FEAT_AVX2, 6, 1},
    {"vpsubq", CPU_FEAT_AVX2, 7, 1},
    {"vpaddsb", CPU_FEAT_AVX2, 8, 1},
    {"vpaddsw", CPU_FEAT_AVX2, 9, 1},
    {"vpaddusb", CPU_FEAT_AVX2, 10, 1},
    {"vpaddusw", CPU_FEAT_AVX2, 11, 1},
    {"vpsubsb", CPU_FEAT_AVX2, 12, 1},
    {"vpsubsw", CPU_FEAT_AVX2, 13, 1},
    {"vpsubusb", CPU_FEAT_AVX2, 14, 1},
    {"vpsubusw", CPU_FEAT_AVX2, 15, 1},
    {"vpand", CPU_FEAT_AVX2, 16, 1},
    {"vpandn", CPU_FEAT_AVX2, 17, 1},
    {"vpor", CPU_FEAT_AVX2, 18, 1},
    {"vpxor", CPU_FEAT_AVX2, 19, 1},
    {"vpcmpeqb", CPU_FEAT_AVX2, 20, 1},
    {"vpcmpeqw", CPU_FEAT_AVX2, 21, 1},
    {"vpcmpeqd", CPU_FEAT_AVX2, 22, 1},
    {"vpcmpgtb", CPU_FEAT_AVX2, 23, 1},
    {"vpcmpgtw", CPU_FEAT_AVX2, 24, 1},
    {"vpcmpgtd", CPU_FEAT_AVX2, 25, 1},
    {"vpminub", CPU_FEAT_AVX2, 26, 1},
    {"vpmaxub", CPU_FEAT_AVX2, 27, 1},
    {"vpminsw", CPU_FEAT_AVX2, 28, 1},
    {"vpmaxsw", CPU_FEAT_AVX2, 29, 1},
    {"vpavgb", CPU_FEAT_AVX2, 30, 1},
    {"vpavgw", CPU_FEAT_AVX2, 31, 1},
    {"vpmullw", CPU_FEAT_AVX2, 32, 1},
    {"vpmulhw", CPU_FEAT_AVX2, 33, 1},
    {"vpmulhuw", CPU_FEAT_AVX2, 34, 1},
    {"vpmuludq", CPU_FEAT_AVX2, 35, 1},
    {"vpmaddwd", CPU_FEAT_AVX2, 36, 1},
    {"vpsadbw", CPU_FEAT_AVX2, 37, 1},
    {"vpunpcklbw", CPU_FEAT_AVX2, 38, 1},
    {"vpunpcklwd", CPU_FEAT_AVX2, 39, 1},
    {"vpunpckldq", CPU_FEAT_AVX2, 40, 1},
    {"vpunpcklqdq", CPU_FEAT_AVX2, 41, 1},
    {"vpunpckhbw", CPU_FEAT_AVX2, 42, 1},
    {"vpunpckhwd", CPU_FEAT_AVX2, 43, 1},
    {"vpunpckhdq", CPU_FEAT_AVX2, 44, 1},
    {"vpunpckhqdq", CPU_FEAT_AVX2, 45, 1},
    {"vpacksswb", CPU_FEAT_AVX2, 46, 1},
    {"vpackssdw", CPU_FEAT_AVX2, 47, 1},
    {"vpackuswb", CPU_FEAT_AVX2, 48, 1},
    {"vphaddw", CPU_FEAT_AVX2, 49, 1},
    {"vphaddd", CPU_FEAT_AVX2, 50, 1},
    {"vphaddsw", CPU_FEAT_AVX2, 51, 1},
    {"vphsubw", CPU_FEAT_AVX2, 52, 1},
    {"vphsubd", CPU_FEAT_AVX2, 53, 1},
    {"vphsubsw", CPU_FEAT_AVX2, 54, 1},
    {"vpmaddubsw", CPU_FEAT_AVX2, 55, 1},
    {"vpsignb", CPU_FEAT_AVX2, 56, 1},
    {"vpsignw", CPU_FEAT_AVX2, 57, 1},
    {"vpsignd", CPU_FEAT_AVX2, 58, 1},
    {"vpmulhrsw", CPU_FEAT_AVX2, 59, 1},
    {"vpshufb", CPU_FEAT_AVX2, 60, 1},
    {"vpmuldq", CPU_FEAT_AVX2, 61, 1},
    {"vpcmpeqq", CPU_FEAT_AVX2, 62, 1},
    {"vpackusdw", CPU_FEAT_AVX2, 63, 1},
    {"vpminsb", CPU_FEAT_AVX2, 64, 1},
    {"vpminsd", CPU_FEAT_AVX2, 65, 1},
    {"vpminuw", CPU_FEAT_AVX2, 66, 1},
    {"vpminud", CPU_FEAT_AVX2, 67, 1},
    {"vpmaxsb", CPU_FEAT_AVX2, 68, 1},
    {"vpmaxsd", CPU_FEAT_AVX2, 69, 1},
    {"vpmaxuw", CPU_FEAT_AVX2, 70, 1},
    {"vpmaxud", CPU_FEAT_AVX2, 71, 1},
    {"vpmulld", CPU_FEAT_AVX2, 72, 1},
    {"vpabsb", CPU_FEAT_AVX2, 73, 1},
    {"vpabsw", CPU_FEAT_AVX2, 74, 1},
    {"vpabsd", CPU_FEAT_AVX2, 75, 1},
    {"vptest", CPU_FEAT_AVX, 76, 1},
    {"vtestps", CPU_FEAT_AVX, 77, 1},
    {"vtestpd", CPU_FEAT_AVX, 78, 1},
    {"vpmovsxbw", CPU_FEAT_AVX2, 79, 2},
    {"vpmovsxbd", CPU_FEAT_AVX2, 81, 2},
    {"vpmovsxbq", CPU_FEAT_AVX2, 83, 2},
    {"vpmovsxwd", CPU_FEAT_AVX2, 85, 2},
    {"vpmovsxwq", CPU_FEAT_AVX2, 87, 2},
    {"vpmovsxdq", CPU_FEAT_AVX2, 89, 2},
    {"vpmovzxbw", CPU_FEAT_AVX2, 91, 2},
    {"vpmovzxbd", CPU_FEAT_AVX2, 93, 2},
    {"vpmovzxbq", CPU_FEAT_AVX2, 95, 2},
    {"vpmovzxwd", CPU_FEAT_AVX2, 97, 2},
    {"vpmovzxwq", CPU_FEAT_AVX2, 99, 2},
    {"vpmovzxdq", CPU_FEAT_AVX2, 101, 2},
    {"vpshufd", CPU_FEAT_AVX2, 103, 1},
    {"vpshuflw", CPU_FEAT_AVX2, 104, 1},
    {"vpshufhw", CPU_FEAT_AVX2, 105, 1},
    {"vpsllw", CPU_FEAT_AVX2, 106, 2},
    {"vpslld", CPU_FEAT_AVX2, 108, 2},
    {"vpsllq", CPU_FEAT_AVX2, 110, 2},
    {"vpsrlw", CPU_FEAT_AVX2, 112, 2},
    {"vpsrld", CPU_FEAT_AVX2, 114, 2},
    {"vpsrlq", CPU_FEAT_AVX2, 116, 2},
    {"vpsraw", CPU_FEAT_AVX2, 118, 2},
    {"vpsrad", CPU_FEAT_AVX2, 120, 2},
    {"vpslldq", CPU_FEAT_AVX2, 122, 1},
    {"vpsrldq", CPU_FEAT_AVX2, 123, 1},
    {"vaddps", CPU_FEAT_AVX, 124, 1},
    {"vaddpd", CPU_FEAT_AVX, 125, 1},
    {"vaddss", CPU_FEAT_AVX, 126, 1},
    {"vaddsd", CPU_FEAT_AVX, 127, 1},
    {"vsubps", CPU_FEAT_AVX, 128, 1},
    {"vsubpd", CPU_FEAT_AVX, 129, 1},
    {"vsubss", CPU_FEAT_AVX, 130, 1},
    {"vsubsd", CPU_FEAT_AVX, 131, 1},
    {"vmulps", CPU_FEAT_AVX, 132, 1},
    {"vmulpd", CPU_FEAT_AVX, 133, 1},
    {"vmulss", CPU_FEAT_AVX, 134, 1},
    {"vmulsd", CPU_FEAT_AVX, 135, 1},
    {"vdivps", CPU_FEAT_AVX, 136, 1},
    {"vdivpd", CPU_FEAT_AVX, 137, 1},
    {"vdivss", CPU_FEAT_AVX, 138, 1},
    {"vdivsd", CPU_FEAT_AVX, 139, 1},
    {"vminps", CPU_FEAT_AVX, 140, 1},
    {"vminpd", CPU_FEAT_AVX, 141, 1},
    {"vminss", CPU_FEAT_AVX, 142, 1},
    {"vminsd", CPU_FEAT_AVX, 143, 1},
    {"vmaxps", CPU_FEAT_AVX, 144, 1},
    {"vmaxpd", CPU_FEAT_AVX, 145, 1},
    {"vmaxss", CPU_FEAT_AVX, 146, 1},
    {"vmaxsd", CPU_FEAT_AVX, 147, 1},
    {"vsqrtps", CPU_FEAT_AVX, 148, 1},
    {"vsqrtpd", CPU_FEAT_AVX, 149, 1},
    {"vsqrtss", CPU_FEAT_AVX, 150, 1},
    {"vsqrtsd", CPU_FEAT_AVX, 151, 1},
    {"vandps", CPU_FEAT_AVX, 152, 1},
    {"vandpd", CPU_FEAT_AVX, 153, 1},
    {"vandnps", CPU_FEAT_AVX, 154, 1},
    {"vandnpd", CPU_FEAT_AVX, 155, 1},
    {"vorps", CPU_FEAT_AVX, 156, 1},
    {"vorpd", CPU_FEAT_AVX, 157, 1},
    {"vxorps", CPU_FEAT_AVX, 158, 1},
    {"vxorpd", CPU_FEAT_AVX, 159, 1},
    {"vaddsubps", CPU_FEAT_AVX, 160, 1},
    {"vaddsubpd", CPU_FEAT_AVX, 161, 1},
    {"vhaddps", CPU_FEAT_AVX, 162, 1},
    {"vhaddpd", CPU_FEAT_AVX, 163, 1},
    {"vhsubps", CPU_FEAT_AVX, 164, 1},
    {"vhsubpd", CPU_FEAT_AVX, 165, 1},
    {"vcvtss2sd", CPU_FEAT_AVX, 166, 1},
    {"vcvtsd2ss", CPU_FEAT_AVX, 167, 1},
    {"vunpcklps", CPU_FEAT_AVX, 168, 1},
    {"vunpckhps", CPU_FEAT_AVX, 169, 1},
    {"vunpcklpd", CPU_FEAT_AVX, 170, 1},
    {"vunpckhpd", CPU_FEAT_AVX, 171, 1},
    {"vmovaps", CPU_FEAT_AVX, 172, 2},
    {"vmovapd", CPU_FEAT_AVX, 174, 2},
    {"vmovups", CPU_FEAT_AVX, 176, 2},
    {"vmovupd", CPU_FEAT_AVX, 178, 2},
    {"vmovdqa", CPU_FEAT_AVX, 180, 2},
    {"vmovdqu", CPU_FEAT_AVX, 182, 2},
    {"vmovddup", CPU_FEAT_AVX, 184, 1},
    {"vmovsldup", CPU_FEAT_AVX, 185, 1},
    {"vmovshdup", CPU_FEAT_AVX, 186, 1},
    {"vmovss", CPU_FEAT_AVX, 187, 3},
    {"vmovsd", CPU_FEAT_AVX, 190, 3},
    {"vmovd", CPU_FEAT_AVX, 193, 2},
    {"vmovq", CPU_FEAT_AVX, 195, 3},
    {"vmovntps", CPU_FEAT_AVX, 198, 1},
    {"vmovntpd", CPU_FEAT_AVX, 199, 1},
    {"vmovntdq", CPU_FEAT_AVX, 200, 1},
    {"vcvtps2pd", CPU_FEAT_AVX, 201, 2},
    {"vcvtdq2pd", CPU_FEAT_AVX, 203, 2},
    {"vcvtpd2ps", CPU_FEAT_AVX, 205, 3},
    {"vcvtpd2dq", CPU_FEAT_AVX, 208, 3},
    {"vcvttpd2dq", CPU_FEAT_AVX, 211, 3},
    {"vcvtdq2ps", CPU_FEAT_AVX, 214, 1},
    {"vcvtps2dq", CPU_FEAT_AVX, 215, 1},
    {"vcvttps2dq", CPU_FEAT_AVX, 216, 1},
    {"vcvtss2si", CPU_FEAT_AVX, 217, 2},
    {"vcvttss2si", CPU_FEAT_AVX, 219, 2},
    {"vcvtsd2si", CPU_FEAT_AVX, 221, 2},
    {"vcvttsd2si", CPU_FEAT_AVX, 223, 2},
    {"vcvtsi2ss", CPU_FEAT_AVX, 225, 4},
    {"vcvtsi2sd", CPU_FEAT_AVX, 229, 4},
    {"vcomiss", CPU_FEAT_AVX, 233, 1},
    {"vucomiss", CPU_FEAT_AVX, 234, 1},
    {"vcomisd", CPU_FEAT_AVX, 235, 1},
    {"vucomisd", CPU_FEAT_AVX, 236, 1},
    {"vcmpps", CPU_FEAT_AVX, 237, 1},
    {"vcmppd", CPU_FEAT_AVX, 238, 1},
    {"vcmpss", CPU_FEAT_AVX, 239, 1},
    {"vcmpsd", CPU_FEAT_AVX, 240, 1},
    {"vshufps", CPU_FEAT_AVX, 241, 1},
    {"vshufpd", CPU_FEAT_AVX, 242, 1},
    {"vmaskmovps", CPU_FEAT_AVX, 243, 2},
    {"vmaskmovpd", CPU_FEAT_AVX, 245, 2},
    {"vpmaskmovd", CPU_FEAT_AVX2, 247, 2},
    {"vpmaskmovq", CPU_FEAT_AVX2, 249, 2},
    {"vlddqu", CPU_FEAT_AVX, 251, 1},
    {"vzeroupper", CPU_FEAT_AVX, 252, 1},
    {"vzeroall", CPU_FEAT_AVX, 253, 1},
    {"vmovmskps", CPU_FEAT_AVX, 254, 1},
    {"vmovmskpd", CPU_FEAT_AVX, 255, 1},
    {"vbroadcastss", CPU_FEAT_AVX, 256, 1},
    {"vbroadcastsd", CPU_FEAT_AVX, 257, 1},
    {"vinsertf128", CPU_FEAT_AVX, 258, 1},
    {"vinserti128", CPU_FEAT_AVX2, 259, 1},
    {"vextractf128", CPU_FEAT_AVX, 260, 1},
    {"vextracti128", CPU_FEAT_AVX2, 261, 1},
    {"vperm2f128", CPU_FEAT_AVX, 262, 1},
    {"vperm2i128", CPU_FEAT_AVX2, 263, 1},
    {"vpermilps", CPU_FEAT_AVX, 264, 2},
    {"vpermilpd", CPU_FEAT_AVX, 266, 2},
    {"vpermps", CPU_FEAT_AVX2, 268, 1},
    {"vpermd", CPU_FEAT_AVX2, 269, 1},
    {"vpermq", CPU_FEAT_AVX2, 270, 1},
    {"vpermpd", CPU_FEAT_AVX2, 271, 1},
};

/* 助记符查找：忽略大小写。cpu_mn_eq 由 lang_cpu_tables.h 提供。 */
static const InsnDef *insn_db_lookup(const char *mn) {
    for (size_t i = 0; i < sizeof INSN_DEFS / sizeof INSN_DEFS[0]; i++) {
        if (cpu_mn_eq(INSN_DEFS[i].mn, mn)) {
            return &INSN_DEFS[i];
        }
    }
    return NULL;
}

#endif /* TATUM_LANG_INSN_TABLES_H */
