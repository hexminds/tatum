/* 自动生成文件，请勿手工编辑。
 * 生成器：tools/gen_insn_tables.py（数据源：tools/insns.dat）
 * 重新生成：python tools/gen_insn_tables.py
 *
 * 指令模式数据库：每条指令的每个操作数形式对应一行模式，由
 * lang_asm.c 中的模式引擎匹配并编码。新增或调整指令形式时只需
 * 修改 tools/insns.dat 并重新运行生成器。
 *
 * 数组定义与查找函数单一定义于 lang_insn_tables.c（ADR-0029），本头只暴露
 * 枚举、结构体定义与 extern 声明；表长度见 INSN_FORMS_COUNT /
 * INSN_DEFS_COUNT 宏（不再用 sizeof 取 extern 数组长度）。
 */
#ifndef TATUM_LANG_INSN_TABLES_H
#define TATUM_LANG_INSN_TABLES_H

#include "lang_cpu_tables.h"

typedef struct {
    unsigned char nops;
    unsigned char ops[4]; /* INSN_OP_* */
    unsigned char pp;     /* 0=NP、1=66、2=F3、3=F2 */
    unsigned char map;    /* 1=0F、2=0F38、3=0F3A、4=MAP4(APX)、
                           * 5=MAP5、6=MAP6、7=MAP7(MSR imm32)、
                           * 8/9/10=XOP 映射 */
    unsigned char opc;    /* map 后的操作码字节 */
    unsigned char role;   /* 0=vvvv 保留、1=NDS（vvvv=op1）、2=NDD（vvvv=op0）、
                           * 3=NDS3（vvvv=op2，rm=op1） */
    unsigned char ext;    /* ModRM.reg 组扩展；0xFF 表示 /r（reg=第一操作数） */
    unsigned char ib;     /* 末尾追加的立即数操作数个数（0/1/2） */
    unsigned char ibw;    /* 立即数的字节宽度：1=imm8（+ib/+ib2）、
                           * 4=+id（VEX MAP7 / XOP 的 imm32） */
    unsigned char w;      /* VEX.W / XOP.W */
    unsigned char l;      /* 0xFF=随操作数，0/1=强制 VEX.L / XOP.L */
    unsigned char store;  /* 非 0：存储形式（reg=最后操作数，rm=第一操作数） */
    unsigned char kind;   /* 0=VEX 前缀、1=传统 SSE 前缀（pp 为强制前缀）、
                           * 2=固定字节序列（无 ModRM）、3=x87、
                           * 4=通用寄存器（宽度由操作数推导）、
                           * 5=直接分支（BR.）、6=EVEX 前缀（+disp8 压缩）、
                           * 7=远指针立即跳转（FAR.：opcode+off16+seg16）、
                           * 8=绝对地址内存（MOFFS.：opcode+offs16，无 ModRM）、
                           * 9=双立即数（ENTER.：opcode+imm16+imm8）、
                           * 10=3DNow!（0F 0F /r + ModRM + 后缀 imm8）、
                           * 11=XOP 前缀（8F + map 8/9/10） */
    unsigned char nfix;   /* kind=2：固定字节个数（1..4） */
    unsigned char fix[4]; /* kind=2：按序发射的固定字节 */
    unsigned char esc;    /* kind=3：x87 转义字节 D8–DF */
    unsigned char x87mode;/* kind=3：0=/m（内存），1=+st（栈寄存器） */
    unsigned char wait;   /* kind=3：非 0 时先发射 0x9B */
    unsigned char d64;    /* kind=4：默认 64 位操作数（不发射 REX.W） */
    unsigned char no66;   /* kind=4：宽度为 2 时不发射 0x66（描述符指令） */
    unsigned char stk;    /* kind=4：立即数的宽度声明是操作数尺寸（ADR-0214）；
                           * word→2 字节操作数、dword→4、qword→8（字段仍 imm32） */
    unsigned char op16;   /* kind=1/2：16 位操作数形式，默认操作数为 32/64 时先发 0x66 */
    unsigned char op32;   /* kind=1/2：32 位操作数形式，默认操作数为 16 时先发 0x66 */
    unsigned char only64; /* kind=2：仅 64 位模式可编码（CDQE/CQO/SWAPGS） */
    unsigned char n64;    /* kind=2：非 64 位模式才可编码（push/pop 段寄存器的
                           * 单字节形式：64 位下非法，16/32 位合法） */
    unsigned char o64ok;  /* kind=2：接受 `o64` 前缀的 REX.W 注入（ADR-0249）。
                           * 汇编器在固定字节前发 0x48；反汇编端对残余 REX.W
                           * （0x48）回显 `o64 `。默认关闭（v1 仅 sysret）。 */
    unsigned char b16;    /* kind=4：仅 bits 16 可选（push imm 的 iw 形式） */
    unsigned char b32;    /* kind=4：仅 bits 32 可选（push imm 的 id 形式） */
    unsigned char b64;    /* kind=4：仅 64 位模式可选（push imm 的 is 形式） */
    unsigned char d16;    /* kind=4：默认操作数宽度 16（bits 16 下不发 0x66） */
    unsigned char imm;    /* kind=4：0=无、1=ib、2=ibu、3=ibs、4=iw、5=id、
                           * 6=is、7=iz（随宽度）、8=io（操作数宽度）、
                           * 9=n1（隐式 1，不发射立即数字节）。
                           * kind=6（APX，ADR-0176）：3=ibs、7=iz，配合
                           * ib=1 表达 map4 的尾随算术立即数；其余情况为 0 */
    unsigned char modrm;  /* kind=4：0=/n、1=/r、2=/N、3=/s、4=/o、5=/f */
    unsigned char br;     /* kind=5：1=jmp、2=jcc、3=call、4=sjmp（只有 rel8） */
    unsigned char ia;     /* kind=1/5：指令级地址尺寸 0=随模式、16/32/64=固定。
                           * kind=5：jcxz/jecxz/jrcxz 的计数寄存器；
                           * kind=1：umonitor/movdir64b/enqcmd(s) 的地址操作数
                           * （异于模式时发 0x67，内存地址寄存器须同宽） */
    unsigned char opc2;   /* kind=5：短分支操作码（EB 或 70+cc） */
    unsigned char tuple;  /* kind=6：EVEX disp8 压缩元组 N（0=不压缩） */
    unsigned char nomask; /* kind=6：非 0 时禁止装饰符（EVEX.aaa 必须为 0） */
    unsigned char lig;    /* kind=6：LL 被忽略的标量形式，不受 AVX512VL 门控 */
    unsigned char bcst;   /* kind=6：匹配时所要求的 {1toN} 数量（0=不限） */
    unsigned char er;     /* kind=6：接受 {rn,rd,ru,rz}-sae 嵌入式舍入 */
    unsigned char sae;    /* kind=6：接受裸 {sae} */
    unsigned char evexb;  /* kind=6：EVEX.b 为 1 = APX 的 ND（新数据目的），
                           * 由 role == NDD 推导；不是广播/舍入（ADR-0174） */
    unsigned char nfok;   /* kind=6：允许 `{nf}`（APX No Flags，EVEX.aaa
                           * bit2）；低两位仍必须为 0（ADR-0174） */
    unsigned char sel;    /* kind=6：只能由 `{evex}`/`{nf}` 选中——
                           * 与同名传统形式同签名时，隐式匹配必须让给
                           * 传统行（ADR-0174 D5） */
    unsigned char noopt;  /* kind=6：不参与 NASM 的可省略操作数规则——
                           * APX 三操作数形式必须标，否则 `add rax, rbx`
                           * 会被补成三操作数（ADR-0175 D5） */
    unsigned char scc;    /* kind=6：APX map4 的 SCC 布局（ADR-0196）——
                           * P1 的 vvvv 是 DFV（直接值），P2 = 0b000 d ssss，
                           * d=ND=0，ssss 来自助记符后缀；与 NF/ND/aaa 互斥 */
    unsigned char r2ok;   /* kind=4/2：支持 APX REX2 前缀替换（ADR-0177 D2、
                           * ADR-0186）。kind=4 为传统 GPR 形式；kind=2 为
                           * FIXED 固定字节形式（段寄存器 push/pop）。
                           * `{rex2}` 或 EGPR 操作数只能命中该标志为 1 的
                           * 形式；其余形式收到 EGPR 报错 */
    unsigned char suffix; /* kind=10：3DNow! 的指令后缀字节（`0F 0F /r`
                           * 之后的 imm8，决定是 pfadd 还是 pfmul） */
    unsigned char is4;    /* VEX/XOP /is4 形式。非 0 时尾随 imm8 的
                           * 高 4 位是一个寄存器号（低 4 位恒 0），
                           * rm/imm4 位置由 w 与操作数个数决定
                           * （四操作数 W0：rm=op2、imm4=op3；W1 反之；
                           *   三操作数 W0：rm=op1、imm4=op2；W1 反之） */
    unsigned char r0;     /* 非 0：ModRM 固定 mod=11、rm=0；reg=op0 的编码
                           * （无操作数时为 0）。tilezero 与 tilerelease
                           * 使用（ADR-0159 D4） */
    unsigned char imm_lead; /* 非 0：立即数在首操作数（`uwrmsr imm32,r64`），
                           * 由 ILEAD 生成；其余形式立即数尾随（ADR-0205） */
    unsigned char no_disasm; /* 非 0：别名行只进汇编、不进反汇编索引
                            * （APX ND 别名，ADR-0204） */
    unsigned char imm_short; /* kind=4：同助记符下存在能接住 int8 值的 `ibs`
                              * 形式（操作数也兼容）。反汇编对这类长立即数
                              * 必须输出 `strict <w>`，否则重编会择优变短
                              * （TC-070 / ADR-0054 D8） */
    unsigned char opt2;   /* kind=4：该形式只在全择优档（-O2+）参与选择；
                           * -O0/-O1 下被 insn_imm_selectable 挡掉
                           * （ADR-0213 D3） */
    unsigned short acc;   /* 每个操作数的访问类（ADR-0065）：3 位一档，
                           * 第 i 个操作数取 (acc >> (3*i)) & 7，
                           * 0=不适用 1=R 2=W 3=RW 4=A；
                           * 数据源 tools/xref_access.dat */
    CpuFeat      feat;    /* 该形式自身所需的最低扩展（全零=不限制） */
} InsnForm;

typedef struct {
    const char    *mn;
    CpuFeat        feat;       /* CPU_FEAT_*；全零表示不限制 */
    unsigned short first_form; /* 该助记符在 INSN_FORMS 中的起始下标 */
    unsigned char  n_forms;
} InsnDef;

/* 操作数类型词：与 tools/insns.dat 中的词汇一一对应。
 * 声明顺序即取值顺序，只允许追加、不得重排或删除。 */
enum {
    INSN_OP_VX, /* vx：xmm/ymm；同一形式内所有 vx 等宽 */
    INSN_OP_VX_MEM, /* vx/mvx：等宽向量寄存器，或内存 */
    INSN_OP_MEM_VX, /* mvx：仅内存，宽度随形式的向量宽度 */
    INSN_OP_XMM, /* xmm：固定 xmm 寄存器 */
    INSN_OP_YMM, /* ymm：固定 ymm 寄存器 */
    INSN_OP_XMM_M16, /* xmm/m16：xmm 或 16 位内存 */
    INSN_OP_XMM_M32, /* xmm/m32：xmm 或 32 位内存 */
    INSN_OP_XMM_M64, /* xmm/m64：xmm 或 64 位内存 */
    INSN_OP_XMM_M128, /* xmm/m128：xmm 或 128 位内存 */
    INSN_OP_YMM_M256, /* ymm/m256：ymm 或 256 位内存 */
    INSN_OP_M32, /* m32：仅 32 位内存，宽度前缀可省略 */
    INSN_OP_M64, /* m64：仅 64 位内存，宽度前缀可省略 */
    INSN_OP_M128, /* m128：仅 128 位内存 */
    INSN_OP_M8, /* m8：仅 8 位内存 */
    INSN_OP_M16, /* m16：仅 16 位内存 */
    INSN_OP_MEM, /* m：仅内存，不限制宽度 */
    INSN_OP_M32_REQ, /* m32!：仅 32 位内存，必须写宽度前缀 */
    INSN_OP_M64_REQ, /* m64!：仅 64 位内存，必须写宽度前缀 */
    INSN_OP_M16_REQ, /* m16!：仅 16 位内存，必须写宽度前缀 */
    INSN_OP_M80_REQ, /* m80!：仅 80 位内存，必须写宽度前缀 */
    INSN_OP_M80, /* m80：仅 80 位内存，宽度前缀可省略 */
    INSN_OP_ST, /* st：x87 栈寄存器 st(0)..st(7) */
    INSN_OP_ST0, /* st0：仅 x87 栈顶 st(0) */
    INSN_OP_XMM0, /* xmm0：固定向量寄存器 xmm0（不参与编码） */
    INSN_OP_AX, /* ax：固定 16 位累加器 ax（不参与编码） */
    INSN_OP_EAX, /* eax：固定 32 位累加器 eax（不参与编码） */
    INSN_OP_RAX, /* rax：固定 64 位累加器 rax（不参与编码） */
    INSN_OP_ECX, /* ecx：固定 32 位寄存器 ecx（不参与编码） */
    INSN_OP_EDX, /* edx：固定 32 位寄存器 edx（不参与编码） */
    INSN_OP_R8, /* r8：8 位通用寄存器 */
    INSN_OP_R16, /* r16：16 位通用寄存器 */
    INSN_OP_R32, /* r32：32 位通用寄存器 */
    INSN_OP_R64, /* r64：64 位通用寄存器 */
    INSN_OP_R8_M8, /* r8/m8：8 位通用寄存器或 8 位内存（宽度由形式确定） */
    INSN_OP_R16_M16, /* r16/m16：16 位通用寄存器或 16 位内存 */
    INSN_OP_R32_M8, /* r32/m8：32 位通用寄存器或 8 位内存 */
    INSN_OP_R32_M16, /* r32/m16：32 位通用寄存器或 16 位内存 */
    INSN_OP_R64_M8, /* r64/m8：64 位通用寄存器或 8 位内存 */
    INSN_OP_R32_M32, /* r32/m32：32 位通用寄存器或 32 位内存 */
    INSN_OP_R64_M64, /* r64/m64：64 位通用寄存器或 64 位内存 */
    INSN_OP_IMM8, /* imm8：8 位立即数（值域在编码阶段检查） */
    INSN_OP_IMM32, /* imm32：32 位立即数（VEX MAP7 / XOP +id；值域在编码阶段检查） */
    INSN_OP_GPR8, /* gpr8：8 位通用寄存器 */
    INSN_OP_GPR16, /* gpr16：16 位通用寄存器 */
    INSN_OP_GPR32, /* gpr32：32 位通用寄存器 */
    INSN_OP_GPR64, /* gpr64：64 位通用寄存器 */
    INSN_OP_GPRW, /* gprW：16/32/64 位通用寄存器 */
    INSN_OP_GPRM8, /* gprm8：8 位通用寄存器或内存（共享宽度） */
    INSN_OP_GPRMW, /* gprmW：16/32/64 位通用寄存器或内存（共享宽度） */
    INSN_OP_MEMG, /* memg：仅内存，宽度与另一操作数共享 */
    INSN_OP_RM8, /* rm8：8 位通用寄存器或 8 位内存（固定宽度源） */
    INSN_OP_RM16, /* rm16：16 位通用寄存器或 16 位内存 */
    INSN_OP_RM16S, /* rm16s：16 位源：16 位通用寄存器或 16 位内存（宽度可省略、不共享） */
    INSN_OP_RM32, /* rm32：32 位通用寄存器或 32 位内存 */
    INSN_OP_RM64, /* rm64：64 位通用寄存器或 64 位内存（分支间接） */
    INSN_OP_CL, /* cl：固定 8 位寄存器 cl */
    INSN_OP_IMM, /* imm：立即数（宽度由编码后缀决定） */
    INSN_OP_VZX, /* vzx：xmm/ymm/zmm；同一形式内等宽 */
    INSN_OP_VZX_MEM, /* vzx/mvzx：等宽向量寄存器（含 zmm），或内存 */
    INSN_OP_MEM_VZX, /* mvzx：仅内存，宽度随形式的向量宽度 */
    INSN_OP_ZMM, /* zmm：固定 zmm 寄存器 */
    INSN_OP_ZMM_M512, /* zmm/m512：zmm 或 512 位内存 */
    INSN_OP_K, /* k：掩码寄存器 k0..k7（reg/rm/vvvv 均可） */
    INSN_OP_M32_BCST, /* m32bcst：32 位内存，{1toN} 广播（EVEX.b） */
    INSN_OP_M64_BCST, /* m64bcst：64 位内存，{1toN} 广播（EVEX.b） */
    INSN_OP_M256, /* m256：仅 256 位内存，宽度前缀可省略 */
    INSN_OP_VSIBX, /* vsibx：VSIB 内存，变址为 xmm */
    INSN_OP_VSIBY, /* vsiby：VSIB 内存，变址为 ymm */
    INSN_OP_VSIBZ, /* vsibz：VSIB 内存，变址为 zmm */
    INSN_OP_MM, /* mm：MMX 寄存器 mm0..mm7 */
    INSN_OP_MM_M64, /* mm/m64：mm 或 64 位内存 */
    INSN_OP_SREG, /* sreg：段寄存器 es/cs/ss/ds */
    INSN_OP_CR, /* cr：控制寄存器 cr0/cr2-cr4/cr8 */
    INSN_OP_DR, /* dr：调试寄存器 dr0-dr7 */
    INSN_OP_TR, /* tr：测试寄存器 tr3-tr7 */
    INSN_OP_ES, /* es：段寄存器 es */
    INSN_OP_CS, /* cs：段寄存器 cs */
    INSN_OP_SS, /* ss：段寄存器 ss */
    INSN_OP_DS, /* ds：段寄存器 ds */
    INSN_OP_FS, /* fs：段寄存器 fs */
    INSN_OP_GS, /* gs：段寄存器 gs */
    INSN_OP_PTRFAR, /* ptrfar：远指针立即数 seg:off（段 16 位，偏移宽度随模式） */
    INSN_OP_MFAR, /* mfar：远内存 m16:N（宽度随模式，必须写 far） */
    INSN_OP_MFARLD, /* mfarld：远内存 m16:16/m16:32（宽度随目的寄存器） */
    INSN_OP_AL, /* al：固定 8 位累加器 al（不参与编码） */
    INSN_OP_MOFFS8, /* moffs8：8 位绝对地址内存（A0/A2） */
    INSN_OP_MOFFS16, /* moffs16：16 位绝对地址内存（A1/A3） */
    INSN_OP_MOFFS32, /* moffs32：32 位绝对地址内存（A1/A3 + 0x66） */
    INSN_OP_R64_M16, /* r64/m16：64 位通用寄存器或 16 位内存（8E 的 64 位源） */
    INSN_OP_M512, /* m512：512 位内存块（宽度前缀可省略） */
    INSN_OP_M16_BCST, /* m16bcst：16 位内存，{1toN} 广播（EVEX.b） */
    INSN_OP_M384, /* m384：384 位内存块（宽度前缀可省略） */
    INSN_OP_TMM, /* tmm：AMX tile 寄存器 tmm0..tmm7（reg/rm/vvvv 均可） */
    INSN_OP_M512SIB, /* m512sib：512 位内存块，强制 SIB（步长寄存器） */
    INSN_OP_R8_M8_REQ, /* r8/m8!：8 位通用寄存器或 8 位内存，内存须写宽度前缀 */
    INSN_OP_R16_M16_REQ, /* r16/m16!：16 位通用寄存器或 16 位内存，内存须写宽度前缀 */
    INSN_OP_R32_M32_REQ, /* r32/m32!：32 位通用寄存器或 32 位内存，内存须写宽度前缀 */
    INSN_OP_R64_M64_REQ, /* r64/m64!：64 位通用寄存器或 64 位内存，内存须写宽度前缀 */
    INSN_OP_GPRM16, /* gprm16：16 位通用寄存器或内存（共享宽度） */
    INSN_OP_GPRM32, /* gprm32：32 位通用寄存器或内存（共享宽度） */
    INSN_OP_GPRM64, /* gprm64：64 位通用寄存器或内存（共享宽度） */
    INSN_OP_MAX
};

/* 操作数类型描述符。kind/flags/err 取值的含义与匹配、诊断行为见 lang_asm.c 的 match_insn_op 与
 * report_match_error 注释。 */
typedef struct {
    unsigned char kind;      /* 0=寄存器/内存、1=gpr 族、2=固定寄存器、3=st、4=st0、5=立即数、6=掩码寄存器、7=MMX、8=段寄存器、9=固定段寄存器、10=远指针立即数、11=绝对地址内存（moffs） */
    unsigned short flags;    /* 1=向量寄存器、2=仅寄存器、4=仅内存、8=固定源、16=拒绝 8 位、32=内存必须显式宽度、64=向量含 zmm、128=广播、256=VSIB、512=必须写 far 修饰符、1024=不参与共享宽度 */
    signed char   reg_w;     /* 固定寄存器宽度（0=共享向量宽度；gpr 族的期望宽度；-1=不允许寄存器） */
    unsigned char reg_code;  /* 固定寄存器编码 */
    signed char   mem_w;     /* 0=不允许内存；-1=随 L；-2=任意；>0=固定宽度 */
    unsigned char err_kind;  /* MATCH_KIND 诊断类别 */
    unsigned char err_width; /* MATCH_WIDTH 诊断类别 */
    unsigned char size_hint; /* MATCH_NEED_SIZE 宽度提示 */
    unsigned char idx_w;     /* VSIB 变址寄存器宽度；0=非 VSIB */
} InsnOpDesc;

/* 表长度（由生成器固定）：extern 数组不能用 sizeof，请用这些宏。 */
#define INSN_FORMS_COUNT 4243
#define INSN_DEFS_COUNT 1873

extern const InsnOpDesc INSN_OP_DESCS[INSN_OP_MAX];
extern const InsnForm INSN_FORMS[INSN_FORMS_COUNT];
extern const InsnDef INSN_DEFS[INSN_DEFS_COUNT];

const InsnDef *insn_db_lookup(const char *mn);

#endif /* TATUM_LANG_INSN_TABLES_H */
