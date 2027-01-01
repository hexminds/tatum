/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef TATUM_LANG_ASM_INTERNAL_H
#define TATUM_LANG_ASM_INTERNAL_H

/* 汇编器内部共享模型与跨模块原型（TC-260 拆分后的单一内部头）。
 * 仅供 src/lang_asm*.c 使用；公共契约仍由 lang_asm.h 提供。 */

#include "isa_audit.h"
#include "lang_asm.h"

#include "compat.h"
#include "diag.h"
#include "lang_cpu_tables.h"
#include "lang_eval.h"
#include "lang_insn_tables.h"
#include "lang_parser.h"
#include "lang_symbol.h"
#include "quote.h"
#include "tatum/tatum.h"

#include <errno.h>
#include <float.h>
#include <inttypes.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ================================================================
 * 数据结构与工具
 * ================================================================ */

/* 重定位项：offset 为被重定位字段在节内的起始偏移；sec_idx == -1 为
 * 普通/外部符号（name 拥有所有权），>= 0 为第 sec_idx 节的 SECTION
 * 符号（name 为 NULL）。 */
typedef struct {
    uint32_t offset;
    uint32_t type; /* LANG_R_X86_64_* */
    int64_t addend;
    char *name;
    int sec_idx;
} AsmReloc;

/* ADR-0282 D2/D3：.cfi_* 帧状态（DWARF 4 §7.4）。instr 累积当前帧的
 * FDE 指令字节；cie/cie_len 缓存上一条 CIE 的内容，同 ABI 的后续帧复用
 * 同一 CIE（与 GCC 的行为一致）。 */
typedef struct {
    bool active;       /* .cfi_startproc 已开、.cfi_endproc 未闭 */
    int code_sec;      /* 函数所在节下标 */
    uint64_t code_off; /* 函数起始偏移（节内） */
    int eh_sec;        /* .eh_frame 节下标 */
    bool has_saved;    /* .cfi_remember_state 已执行 */
    int line, col;     /* .cfi_startproc 的位置（收口报错用） */
    SBuf instr;        /* 当前帧的 FDE 指令字节 */
    uint8_t cie[32];   /* 上一条 CIE 的内容 */
    size_t cie_len;
    uint64_t cie_off; /* 上一条 CIE 在 .eh_frame 内的偏移 */
    bool cie_valid;
    int pass_seen;        /* CIE 缓存属于哪一趟（换趟要重置：第一趟只记尺寸） */
    int last_fde_len_off; /* 最后一个 FDE 的长度字段在 .eh_frame 内的偏移 */
    bool left_open;       /* 第一趟结束时帧未闭合（收口统一报一次，ADR-0282 D3） */
} LangCfiState;

typedef struct {
    char *name;          /* 段名，拥有所有权 */
    uint64_t size;       /* 第一趟累计的字节数 */
    uint64_t file_off;   /* 输出拼接偏移（第二趟开始前分配） */
    SBuf bytes;          /* 第二趟写出的字节 */
    LangSecType type;    /* 节类型（sh_type 映射） */
    uint32_t flags;      /* SHF_* 位 */
    int bits;            /* 节位宽 16/32（ADR-0224）：OMF 用 P 位逐节表达 */
    uint64_t attr_align; /* align 伪指令声明的对齐（2 的幂） */
    uint64_t max_align;  /* 节内最大数据/指令对齐 */
    bool attrs_declared; /* 是否显式声明过节属性 */
    bool align_declared; /* 是否显式声明过 `align=`（ADR-0082 D4） */
    /* ADR-0278 D2：COFF COMDAT 声明（仅 tatum 方言 + win32/win64）。
     * comdat_sel 为 0 表示未声明，1-6 为 COFF 选择号；leader/assoc 名字
     * 借用驻留池，第一趟末统一校验（asm_validate_comdat）。 */
    uint8_t comdat_sel;
    uint16_t comdat_assoc;         /* 校验后：1 起始的关联节号（仅选择 5） */
    const char *comdat_leader;     /* `leader=<sym>` 原文 */
    const char *comdat_assoc_name; /* `assoc=<section>` 原文 */
    int comdat_line;
    int comdat_col;
    /* ASM86 绝对段（ADR-0162 D2/D4）：abs_base 为物理基址（段落值 << 4），
     * absolute 表示该节来自 `SEGMENT AT`。has_init/first_init 记录节内
     * 第一处真实数据/指令的偏移，ROM 映像只复制这一区间。 */
    bool absolute;
    uint64_t abs_base;
    bool has_init;
    uint64_t first_init;
    /* MASM 简化段（ADR-0218）：0=非简化段，1=_TEXT，2=_DATA，3=CONST，
     * 4=_BSS，5=STACK，6=FAR_DATA*。基址在第一趟后统一分配。 */
    int masm_role;
    AsmReloc *relocs; /* 重定位表 */
    size_t n_relocs, cap_relocs;
} Section;

/* CPU 能力位、CPU 型号表与指令 -> 扩展映射由 lang_cpu_tables.h 提供，
 * 该文件由 tools/gen_cpu_tables.py 生成。 */

/* 直接分支记录：用于第一趟布局后的松弛判定。 */
typedef struct {
    size_t stmt;      /* 语句下标，对应 branch_near 数组 */
    int cc;           /* -1：jmp；0..15：jcc 条件码 */
    LangExpr *target; /* 目标表达式，拥有所有权 */
    int sec;          /* 段下标 */
    uint64_t off;     /* 段内起始偏移 */
    uint32_t size;    /* 当前编码长度 */
    bool expand;      /* 目标 cpu 无 i386：放不下时展开成「短跳 + rel16」 */
} BranchRec;

/* 一次引用的访问类（ADR-0065 D2）。数值只用于显示排序与 3 位打包
 * （`InsnForm.acc`），大小关系 R < W < RW < A 是显示次序的一部分。 */
typedef enum {
    REF_ACC_NONE = 0,  /* 该位置不参与（`acc` 里的 0，或操作数不可能是内存） */
    REF_ACC_READ = 1,  /* R：读该内存 */
    REF_ACC_WRITE = 2, /* W：写该内存，且指令不读它 */
    REF_ACC_RW = 3,    /* RW：先读后写 */
    REF_ACC_ADDR = 4   /* A：只取地址/取值，不访存（lea/立即数/数据/跳转目标） */
} RefAccess;

/* RIP 相对位移回填：编码 ModRM 时指令总长尚未确定（尾随立即数在
 * ModRM 之后写入，lock/rep 前缀在指令体之外），先记下 disp32 在指令
 * 体内的偏移，指令完整拼装后由 resolve_rip_fixes 统一求值回填。 */
typedef struct {
    LangExpr *expr; /* 目标表达式，拥有所有权 */
    size_t off;     /* 指令体内 disp32 起始偏移 */
    int line, col;
    RefAccess acc; /* 该内存操作数的访问类（ADR-0065）：记录的时刻才知道
                    * 它是第几个操作数，回填时刻 `cur_ol` 已经清掉了 */
} RipFix;

/* global/extern 声明项：符号名（拥有所有权）与声明位置（诊断用）。 */
typedef struct {
    char *name;
    int line, col;
} DeclEntry;

/* 符号特殊属性的种类（ADR-0093 D3）：一个 `TypeDecl` 只承载一种属性，
 * 同一符号出现两个不同属性时报 AS257（类型词之间沿用 AS160）。 */
typedef enum {
    SYM_ATTR_TYPE = 0, /* sym_type */
    SYM_ATTR_BIND,     /* weak */
    SYM_ATTR_VIS,      /* hidden/protected/internal/default */
    SYM_ATTR_PRIVEXT   /* Mach-O private_extern */
} SymAttrKind;

/* `type` 指令与 NASM `global sym:特殊词` 声明项（ADR-0046 / ADR-0089 /
 * ADR-0093）：符号名（拥有所有权）、声明位置与一种特殊属性。 */
typedef struct {
    char *name;
    int line, col;
    SymAttrKind kind;
    LangSymType type;
    LangSymBind bind;
    LangSymVis vis;
} TypeDecl;

/* 语句类别（ADR-0060 D3 / TC-091）：统计附录要区分「指令条数」与
 * 「数据声明条数」，而 `b_len` 只知道「有没有字节」——`align` 会写填充
 * 字节却不是指令，`resb` 有大小却没有字节。类别在 `asm_stmt_inner()`
 * 的**分派点**标注，不在渲染期拿首 token 比伪指令名（那样口径会随新
 * 伪指令漂移）。 */
enum { LST_KIND_OTHER = 0, LST_KIND_INSN = 1, LST_KIND_DATA = 2 };

/* 清单（listing）记录：一条语句在输出中的位置与字节。
 * sec/off/size 来自第一趟布局（权威偏移），b_off/b_len 来自第二趟实际
 * 写入的字节区间（nobits 段没有字节，两者为 0）。 */
typedef struct {
    int sec;        /* 语句处理完时的当前段；-1 表示尚未进入任何段 */
    uint64_t off;   /* 段内起始偏移 */
    uint64_t size;  /* 该语句在第一趟计入的长度 */
    uint64_t base;  /* 该语句生效的 org 基址 */
    uint64_t b_off; /* 第二趟字节在段缓冲中的起点 */
    uint32_t b_len; /* 第二趟实际写出的字节数 */
    int kind;       /* LST_KIND_*；清单统计用（ADR-0060 D2） */
    bool listed;    /* 语句开始时 `[list]` 是否打开（ADR-0210 / TC-298） */
} LstRec;

/* 清单交叉引用记录（ADR-0028）：符号完整名 + 引用该符号的语句行号与列号
 * （列号 ADR-0062：取标识符记号的起始列，1 起）+ 访问类（ADR-0065）。
 * 只在 want_list 为真时收集，去重后与趟序无关。 */
typedef struct {
    char *name; /* 拥有所有权 */
    int line;
    int col;
    RefAccess acc; /* ADR-0065 */
} XrefRec;

/* 前向声明：Asm 保存「当前正在发射的指令操作数表」的指针，用于把
 * 访问类按操作数序号摊开（ADR-0065 D4）；完整定义在 parse 一侧。 */
typedef struct OperandList OperandList;

/* 交叉引用去重表的槽（ADR-0034 D1）：开放寻址，键 = (名字指针, 行号)。
 * 名字的副本归 xrefs[] 所有，这里只记指针，不重复分配。 */
typedef struct {
    const char *name; /* NULL = 空槽 */
    uint64_t hash;
    int line;
    int col; /* 填进原来的填充位，槽仍是 24 字节（ADR-0062 D5） */
} XrefSlot;

/* NASM 方言的 `equ` 常量（ADR-0074 D3）：布局期定义，表达式里按纯数值
 * 参与，不产生重定位。名字借用驻留池；数量小，线性查找。 */
typedef struct {
    const char *name;
    int64_t value;
} AsmEqu;

/* MASM 类型注册表（ADR-0231 B4 / TC-331）：STRUCT/STRUC/UNION/RECORD/
 * TYPEDEF 的类型名 -> 布局信息。名字借用驻留池；数量小，线性查找。 */
typedef enum {
    MASM_TY_STRUCT = 0, /* STRUCT / STRUC：字段按对齐顺序排列 */
    MASM_TY_UNION,      /* UNION：字段全部落在 0 偏移、尺寸取最大 */
    MASM_TY_RECORD,     /* RECORD：位字段，总位宽 <= 32 */
    MASM_TY_TYPEDEF     /* TYPEDEF：别名（PTR/NEAR/FAR/已有类型） */
} MasmTypeKind;

typedef struct {
    const char *name; /* 字段名（借用驻留池） */
    int64_t offset;   /* struct/union：字节偏移；record：位位移（自低位） */
    int64_t size;     /* struct/union：字节尺寸（record 恒 0） */
    int64_t elem;     /* struct/union：元素宽度（实例化逐项写出的字节数） */
    int64_t width;    /* record：位宽 */
    int64_t mask;     /* record：位掩码 */
    int64_t def;      /* record：字段默认初值（`=init`），缺省 0 */
} MasmField;

typedef struct {
    const char *name; /* 类型名（借用驻留池） */
    MasmTypeKind kind;
    int64_t size;  /* 总字节数（record 取 1/2/4） */
    int64_t align; /* struct 对齐（缺省 2；union/record 记 1） */
    MasmField *fields;
    size_t n_fields, cap_fields;
    const char *target; /* typedef：目标类型名（借用驻留池） */
} MasmType;

/* OMF 组声明（ADR-0223 D9）：组名借用驻留池，成员是节下标。 */
typedef struct {
    const char *name;
    int *secs;
    size_t n_secs, cap_secs;
} AsmGroup;

typedef struct {
    const char *file;
    Section *secs;
    size_t n_secs, cap_secs;
    int cur;                /* 当前段下标；-1 表示尚未进入任何段 */
    uint64_t org_base;      /* org 设置的起始地址，默认 0 */
    const char *last_label; /* 局部标签归属基，借用驻留池 */
    LangPool *pool;         /* 文本驻留池（ADR-0037） */
    LangSymtab syms;
    AsmEqu *equs; /* NASM 方言的 `equ` 常量（ADR-0074 D3） */
    size_t n_equs, cap_equs;
    int pass;                 /* 1 或 2 */
    LangAsmFormat format;     /* 输出格式（elf64 下地址/求值行为不同） */
    int number_overflow;      /* 0 = A 族越界报 AS023 拒收（默认）；
                               * 1 = 报 AS241 警告并截断（ADR-0068） */
    int opt_level;            /* 编码择优档位（ADR-0213）：TATUM_OPT_FULL（0，
                               * 默认全择优）、TATUM_OPT_NONE（-O0）、
                               * TATUM_OPT_IMM（-O1）。 */
    int max_rep;              /* `times` 单条语句的重复上限（ADR-0073 D4）：
                               * 与 `%rep`/`#repeat` 共用 `--max-rep` 口径 */
    int nasm;                 /* 非 0：NASM 方言（ADR-0074 D3）。只影响
                               * `equ`、section 空格属性、裸内存默认宽度、
                               * `align` 默认填充与 `d16` 的模式默认。 */
    int asm86;                /* 非 0：ASM86/MASM 方言族（ADR-0162/0217）。影响
                               * 数字解码、裸数据符号的内存默认、绝对段与
                               * OFFSET；asm86 与 masm 都为真。 */
    int masm;                 /* 非 0：MASM 扩展构造（ADR-0217）。 */
    int masm_model;           /* MASM simplified segment model: 0=none,
                               * 1=tiny, 2=small, 3=compact, 4=medium, 5=large, 6=huge, 7=flat */
    uint64_t masm_stack_size; /* tiny records, small..huge use as STACK size. */
    bool masm_bss;            /* inside `.DATA?` */
    int masm_radix;           /* .RADIX default base (2..16, default 10) */
    bool masm_dosseg;         /* .DOSSEG ordering flag */
    const char *masm_entry;   /* END <entry> symbol if provided */
    int masm_casemap;         /* OPTION CASEMAP: 0=ALL, 1=NONE, 2=NOTPUBLIC */
    bool masm_dotname;        /* OPTION DOTNAME */
    bool masm_expr32;         /* OPTION EXPR32 */
    int masm_proc_vis;        /* OPTION PROC: 0=PUBLIC, 1=PRIVATE, 2=EXPORT */
    int compat_asm86;         /* 非 0：后端编码兼容（ADR-0162 D3），与
                               * asm86 正交；目前影响 reg,reg 方向位。 */
    int bin_gap_fill;         /* bin/ROM 输出里段内 `org` 空洞的填充字节：
                               * 取 `--rom-fill`，只给 `--rom-size` 时为 0xFF。
                               * 仅 `--compat asm86` 使用（原 ASM86 用 0xFF
                               * 填充 `ORG` 前跳留下的空隙，见 1982 BIOS）。 */
    int asm86_branch;         /* 当前指令是直接分支/调用：裸标识符按立即数
                               * 而不是内存操作数解析（ADR-0162 D2）。 */
    int asm86_no_width;       /* 当前指令（lds/les）不从符号推导内存宽度：
                               * 远指针宽度由目的寄存器决定。 */
    /* ASM86 符号宽度（DB=1/DW=2/DD=4、LABEL BYTE/WORD/DWORD）：裸符号
     * 作内存操作数时用它选择 8/16 位形式（`CMP MFG_TST,1`）。名字借用
     * 驻留池，数量小，线性查找。 */
    struct {
        const char *name;
        int width;
    } *sym_w;
    size_t n_sym_w, cap_sym_w;
    /* MASM `LENGTH`/`SIZE`（ADR-0217）：数据标签首个初始化器的外层
     * `DUP` 计数；无 `DUP` 记 1。与 sym_w 同生命周期。 */
    struct {
        const char *name;
        int64_t length;
    } *sym_len;
    size_t n_sym_len, cap_sym_len;
    /* `LABEL FAR/NEAR` 的远近属性（ADR-0163）：直接 `JMP/CALL` 到同段的
     * FAR 标签时发 `EA/9A` 绝对远分支。名字借用驻留池，线性查找。 */
    struct {
        const char *name;
        int far;
    } *sym_far;
    size_t n_sym_far, cap_sym_far;
    /* PROC/ENDP 远近栈：`RET` 在 FAR 过程里编成 RETF（ADR-0162 D2）。
     * ASM86 允许 NEAR 过程嵌套在另一个过程里。 */
    struct {
        const char *name;
        int far;
    } proc[32];
    int proc_depth;
    /* ASM86 相位布局（ADR-0162 D3，仅 --compat asm86）：标签定义时的
     * PROC/ENDP 序号；前向 `JMP` 只有在不跨 PROC/ENDP 时才用
     * `EB rel8 + NOP` 填充到近分支长度。名字借用驻留池。 */
    int proc_epoch;
    struct {
        const char *name;
        int epoch;
    } *lbl_epoch;
    size_t n_lbl_epoch, cap_lbl_epoch;
    /* 前向 `JMP` 的相位候选：语句下标、目标标签、语句处的 PROC 序号。 */
    struct {
        size_t stmt;
        const char *name;
        int epoch;
    } *phase;
    size_t n_phase, cap_phase;
    /* 前向 `OFFSET` 的相位补偿（原 ASM86 行为，TC-222 后续）：
     * `MOV <非 AX 寄存器>, OFFSET <前向标签>` 之后多写一个 `nop`。
     * 依据是 1981/1982 两版 BIOS 的逐字节对照：`MOV SI/DI/BP/SP,OFFSET`
     * 都有该 `nop`，唯一例外是 `MOV AX,OFFSET D11`（无）；内存目的
     * （`MOV var,OFFSET …`）也没有。第一趟登记语句，第二趟据此补字节。 */
    int nop_after; /* 当前指令要求尾随 0x90（第一趟判定） */
    size_t *extra_nop;
    size_t n_extra_nop, cap_extra_nop;
    int default_mode; /* NASM `default rel|abs`：-1 未声明、
                       * 0 abs、1 rel（ADR-0083 D2） */
    /* `incbin` 的文件搜索目录（ADR-0085 D4），借用调用方数组。 */
    const char *const *include_dirs;
    int n_include_dirs;
    /* Optional dependency sink for incbin asset tracking (ADR-0266). */
    LangIr *deps_ir;

    /* NASM `struc` 一族（TC-109 / ADR-0074 D8）：绝对偏移定义上下文。
     * NASM 用 `[absolute N]` 实现，tatum 没有绝对段，改用已有的 equ 常量表
     * ——成员值是纯数值，表达式求值不用改。不嵌套（详见 asm_struc 上方
     * 注释），数组只留一位；留成数组是为了让 `struc_depth` 的读法统一。 */
    struct {
        const char *name; /* 结构名（同时是 equ 名），借用驻留池 */
        int64_t base;     /* 起始偏移（struc NAME, base，缺省 0） */
        int64_t off;      /* 当前绝对偏移 */
        int sec;          /* 进入前的段下标（-1 = 尚未进段），endstruc 恢复 */
    } struc[1];
    int struc_depth;

    /* MASM 类型注册表（ADR-0231 B4 / TC-331）：STRUCT/STRUC/UNION/RECORD/
     * TYPEDEF 定义的类型。名字借用驻留池，线性查找。 */
    MasmType *masm_types;
    size_t n_masm_types, cap_masm_types;

    /* MASM STRUCT/STRUC/UNION 定义上下文（可嵌套：联合可嵌在结构里）。
     * kind 取 MASM_TY_STRUCT / MASM_TY_UNION。字段偏移为绝对偏移（相对
     * 结构基址 0），嵌套时用父帧的 off 作 base。 */
    struct {
        const char *name; /* 类型名（借用驻留池） */
        int kind;         /* MASM_TY_STRUCT / MASM_TY_UNION */
        int64_t base;     /* 进入时的父偏移（字段的绝对基址） */
        int64_t off;      /* struct：当前追加偏移；union：最大字段尺寸 */
        int64_t align;    /* 对齐（STRUCT 缺省 2；UNION 记 1） */
    } *masm_ty;
    size_t n_masm_ty, cap_masm_ty;

    /* MASM 数据标签 -> 类型名（用于 `var.field` 成员访问与 `TYPE var`）。
     * 名字借用驻留池，线性查找。 */
    struct {
        const char *name; /* 数据符号名 */
        const char *type; /* MASM 类型名 */
    } *sym_ty;
    size_t n_sym_ty, cap_sym_ty;

    /* MASM B5 procedure model (ADR-0231 B5 / TC-364). */
    struct {
        bool active;
        bool has_frame;
        bool prologue_emitted;
        int far;
        int cc; /* MasmCallConv */
        const char *uses_regs[16];
        size_t n_uses;
        struct MasmFrameVar {
            const char *name;
            const char *type;
            int64_t disp;
            int elem_width;
            int64_t total_size;
            bool is_param;
        } *vars;
        size_t n_vars, cap_vars;
        int64_t param_bytes;
        int64_t local_bytes;
        bool is_seh_frame;
        bool seh_prolog_done;
        bool seh_has_pdata;
        int seh_code_sec;
        uint32_t seh_begin_off;
        int seh_xdata_sec;
        uint32_t seh_xdata_off;
        int seh_pdata_sec;
        uint32_t seh_pdata_off;
        uint8_t seh_frame_reg;
        uint8_t seh_frame_off;
        uint8_t seh_codes[64];
        size_t n_seh_codes;
    } masm_frame;
    struct MasmHllFrame {
        int kind; /* 0=IF, 1=WHILE, 2=REPEAT */
        const char *lbl_start;
        const char *lbl_next;
        const char *lbl_cont;
        const char *lbl_end;
        bool seen_else;
    } masm_hll[32];
    int n_masm_hll;
    int masm_hll_id;
    struct MasmProto {
        const char *name;
        int far;
        int cc; /* MasmCallConv */
        int param_widths[32];
        size_t n_params;
        int64_t param_bytes;
    } *masm_protos;
    size_t n_masm_protos, cap_masm_protos;

    /* NASM `[absolute N]` 绝对空间（ADR-0209 / TC-297）：深度只有 0/1，
     * 再次进入是重置基址而不是嵌套。空间内标签写成 equ 常量（值为
     * abs_base + abs_off），`res*`/`alignb` 只推进 abs_off，不碰当前节。 */
    int abs_depth;
    int64_t abs_base;
    int64_t abs_off;

    /* NASM `[list ±]`（ADR-0210 / TC-298）：后续语句是否进入清单。只影响
     * `render_listing`，不影响布局与目标字节；每趟开头重置为真。 */
    bool list_on;

    /* NASM `[warning]` 的越界策略覆盖（ADR-0211 / TC-299）：-1 跟随
     * `number_overflow`，0 静默截断，1 警告截断，2 报错；每趟重置。 */
    int warn_overflow;

    /* NASM `[map]`（ADR-0212 / TC-300）：第一条生效；path 为 NULL 时
     * 写 stdout。只收集文本，实际写文件由调用方完成。 */
    bool map_seen;
    bool map_all;
    const char *map_path;

    /* `istruc`/`at`/`iend`：正在实例化的结构与起点（段内偏移）。 */
    bool in_istruc;
    const char *istruc_name; /* 结构名（借用驻留池） */
    int64_t istruc_base;     /* 结构名对应的绝对基值 */
    int64_t istruc_size;     /* `NAME_size` 的值 */
    uint64_t istruc_start;   /* 实例化起点（段内偏移） */
    int bits;                /* 代码位宽：16 或 64，由 bits 伪指令设置
                              * （默认 64）。16 位模式下默认操作数为 16、
                              * 地址按 16 位组合寄存器编码。 */

    /* 第一趟按定义/声明顺序收集的符号（finalize 时映射为 LangObj.syms） */
    LangObjSym *sym_order;
    size_t n_sym_order, cap_sym_order;

    /* OMF `group` 声明（ADR-0223 D9）；非 OMF 恒为空。 */
    AsmGroup *groups;
    size_t n_groups, cap_groups;

    /* global/extern 声明（第一趟收集；校验在第一趟末） */
    DeclEntry *global_decls, *extern_decls;
    size_t n_globals, cap_globals;
    size_t n_externs, cap_externs;

    /* `type` 指令声明（ADR-0046；同一时机收集与校验） */
    TypeDecl *type_decls;
    size_t n_types, cap_types;

    bool seen_org;
    bool seen_stmt; /* 已处理过汇编语句（org 位置检查用） */

    bool cpu_restricted;  /* 是否由 cpu 伪指令限制能力 */
    CpuFeat cpu_feat;     /* 当前允许的指令集扩展位 */
    const char *cpu_name; /* 当前 cpu 名（静态表项或 "all"） */

    int *branch_near; /* 每条语句的分支布局：0 = rel8，1 = 近分支
                       * （rel16/rel32），2 = 展开（短跳 + rel16，
                       * 仅无 i386 的 cpu） */
    /* 每条语句第一趟是否已报过错（nstmt 项，与 branch_near 同批分配）。
     * 第二趟据此跳过已报错的语句，避免同一条错误重复输出（ADR-0039 D5）。 */
    bool *failed_stmt;
    size_t cur_index;      /* 当前语句下标（编码分支时使用） */
    bool collect_branches; /* 第一趟布局时收集 BranchRec */
    BranchRec *branches;
    size_t n_branches, cap_branches;

    /* 松弛阶段求值分支目标时覆盖 `$` 的当前位置（BranchRec 偏移） */
    int64_t cur_override;
    bool has_cur_override;

    /* #assert 求值上下文（ADR-0250 D3/D4）：第二趟结束后逐条求值断言条件。
     * in_assert 为真时 `$`/`$$` 改用第一趟记录的 assert_sec/assert_off 位置，
     * 且 sym_kind/section_of 等布局后内建可用。 */
    bool in_assert;
    int assert_sec;      /* 当前断言第一趟记录的节下标；-1 = 尚未定位 */
    uint64_t assert_off; /* 当前断言第一趟记录的节内偏移 */

    /* reflect 元数据（ADR-0251）：.tatum.symtab/.tatum.strtab 的惰性节句柄与
     * 单目标内的名字驻留表（第一趟建立，第二趟查用）。asm_init 不 memset，
     * 这几个字段必须在 asm_init 里显式置初值。 */
    int tatum_symtab; /* .tatum.symtab 节下标；-1 = 尚未创建 */
    int tatum_strtab; /* .tatum.strtab 节下标；-1 = 尚未创建 */
    struct {
        const char *name; /* 驻留池中的名字，借用 */
        uint32_t off;     /* 在 .tatum.strtab 内的偏移 */
    } *tatum_strs;
    size_t n_tatum_strs, cap_tatum_strs;

    /* 第二趟编码期间积累的 RIP 相对位移回填项 */
    RipFix *rip_fixes;
    size_t n_rip_fixes, cap_rip_fixes;

    /* 清单记录：want_list 为真时按语句下标一一对应（ir->n 项） */
    bool want_list;
    LstRec *list;
    /* 当前语句的类别（ADR-0060 D3）：`asm_stmt_inner()` 的分派点写，
     * `asm_stmt()` 读完存进 `LstRec.kind`。 */
    int cur_kind;

    /* 清单的交叉引用（ADR-0028）：符号求值入口在 want_list 时追加，
     * (名字, 行号) 去重；渲染时按符号聚合（符号表另走 sym_order）。
     * 去重走开放寻址表（ADR-0034 D1），不开 -l 时不分配。 */
    XrefRec *xrefs;
    size_t n_xrefs, cap_xrefs;
    XrefSlot *xref_slots; /* 长度 xref_nbuckets（2 的幂），空槽 name == NULL */
    size_t xref_nbuckets;
    /* 当前正在发射的指令（ADR-0065 D4）：操作数表指针 + 形式的访问串，
     * `op_access()` 靠指针差把操作数序号还原出来。`emit_insn_form()`
     * 入口设置，`asm_stmt_inner()` 每条语句清空——离开指令发射后一律
     * 按 `A`（取地址/取值）记，数据伪指令与分支目标都用这个默认。 */
    const OperandList *cur_ol;
    unsigned short cur_acc;

    /* 语句级编码选择装饰符（ADR-0174）：`{evex}` 只允许 EVEX 形式命中，
     * `{nf}` 在此之上还要求形式声明 NFOK 并把 EVEX.aaa 的 bit2 置 1。
     * `{nf}` 隐含 `{evex}`（NASM 实测字节相同），故两者可同时为真。
     * `asm_body()` 每句开头清零，避免跨语句泄漏。 */
    unsigned char enc_evex;
    unsigned char enc_nf;
    /* `{rex2}`（ADR-0177 D3）：只允许 R2OK 传统形式命中，并把 REX 前缀
     * 换成 APX REX2（`D5 payload`）。与 `{evex}`/`{nf}` 互斥。
     * `asm_body()` 每句开头清零，避免跨语句泄漏。 */
    unsigned char enc_rex2;
    /* `o64`（ADR-0249）：只允许 O64OK 的 FIXED 形式命中，并在固定字节前
     * 注入 REX.W（0x48）。`asm_body()` 每句开头清零，避免跨语句泄漏。 */
    unsigned char enc_o64;
    /* 默认方言的立即数宽度前缀放行（ADR-0215 D4）：当前助记符存在 STK
     * 形式时为 1，`parse_operand()` 据此接受 `push word 1` 一类写法。
     * `asm_body()` 每句按助记符重设，不跨语句泄漏。 */
    unsigned char imm_w_stk;
    /* APX SCC（ADR-0196）：`ccmp`/`ctest` 的条件码来自助记符后缀，
     * DFV 来自第一个 `{dfv=...}` 或常量 spec4。三者都是语句级编码
     * 字段，不进入操作数表；`asm_body()` 每句开头重置。 */
    int enc_scc;           /* 0..15；-1 表示该助记符不是 ccmp/ctest */
    unsigned char enc_dfv; /* 0..15，位序 OF,SF,ZF,CF */
    unsigned char enc_dfv_set;
    const char *enc_mn; /* 诊断用助记符原文（别名不退回基础名） */
    /* ADR-0282 D2/D3：.cfi_* 帧状态（只在 NASM + ELF 对象格式下使用）。 */
    LangCfiState cfi;
    /* `--report-isa` 收集器（TC-531 / ADR-0311）：只挂在第二趟的 Asm 上；
     * NULL 时编码路径零开销。 */
    struct IsaAuditCollector *audit;
} Asm;

/* `wrt` 修饰的语义判据（ADR-0090 D1/D2、ADR-0092 D1）：只在 nasm 方言 +
 * ELF 对象格式下有效，认 `..gotpc`/`..gotoff`/`..got`/`..plt`/`..sym`。
 * 名字大小写敏感；其他名字一律 AS256——不能退化成普通表达式以外的静默
 * 行为。 */
enum {
    WRT_KIND_GOTPC = 0,
    WRT_KIND_GOTOFF,
    WRT_KIND_GOT,
    WRT_KIND_PLT,
    WRT_KIND_SYM,
    WRT_KIND_NONE = -1,
};

/* ---------------- 引用感知求值（elf64 重定位产生） ---------------- */

/* 表达式中的一个符号引用：coef 为累计系数，contrib 为 `$` 的位置
 * 偏移（IDENT 恒 0），is_section 标记 `$` 的 SECTION 符号引用。 */
typedef struct {
    const char *name; /* 借用表达式原文（IDENT）；`$` 为 NULL */
    int64_t coef;
    int64_t contrib;
    bool is_section;
} SymRef;

/* 表达式求值结果：value 为常量部分，refs 为符号引用集合。 */
typedef struct {
    int64_t value;
    SymRef refs[8];
    int n_refs;
    const char *wrt; /* ADR-0090：nasm 后缀修饰名（借用表达式原文） */
} SymRefs;

/* ================================================================
 * 操作数切分
 * ================================================================ */

typedef struct {
    size_t start;
    size_t len;
} Slice;

/* ================================================================
 * 操作数模型与解析
 * ================================================================ */

typedef enum { OP_REG, OP_MEM, OP_IMM, OP_ST, OP_FARPTR } OpKind;

typedef struct {
    OpKind kind;
    int width;         /* 显式宽度前缀（字节），0 表示未给 */
    int decl_w;        /* NASM 方言：byte/word/dword/qword 声明的**立即数**
                        * 宽度（非 strict，只约束形式选择、不禁止优化，
                        * `add eax, dword 1` 仍落 83 C0 01）。ADR-0074 D3 */
    bool strict;       /* strict <width>：强制指定编码宽度 */
    bool far;          /* `far` 操作数修饰符（仅内存操作数与远指针） */
    int br_dist;       /* NASM 方言的分支距离修饰：0=未给、1=short（强制
                        * rel8）、2=near（强制 rel16/32，不参与松弛）。
                        * 只对直接分支的操作数有意义，ADR-0074 D3 */
    const RegDef *seg; /* 段超越前缀（es/cs/ss/ds）；NULL 表示未写 */
    int mask;          /* {k1}..{k7} 装饰符；0 表示无 */
    bool zeroing;      /* {z} 零合并装饰符 */
    int bcst;          /* {1toN} 广播装饰符；0 表示无 */
    int rc;            /* {rn-sae}..{rz-sae}/{sae}：1..4=RC 值，
                        * 5=sae；0 表示无 */
    const RegDef *reg; /* OP_REG */
    int st;            /* OP_ST：x87 栈寄存器下标 0..7 */
    bool rip_rel;      /* [rel ...] */
    bool addr_force32; /* NASM 方言：括号内写 `dword` 强制 disp32
                        * （`lea rdi, [dword rdi - 2]`）。ADR-0074 D8 */
    bool vsib;         /* OP_MEM：变址是向量寄存器（VSIB，gather/scatter） */
    const RegDef *base;
    const RegDef *index;
    int scale;
    LangExpr *disp; /* OP_MEM 位移表达式，拥有所有权 */
    bool disp_has_symbol;
    LangExpr *imm;    /* OP_IMM，拥有所有权 */
    LangExpr *fp_seg; /* OP_FARPTR：段选择子表达式，拥有所有权 */
    LangExpr *fp_off; /* OP_FARPTR：偏移表达式，拥有所有权 */
    int line, col;
} Operand;

/* 一条指令的操作数列表；最多四个（vinsertf128/vextractf128 等 AVX
 * 形式需要“目标、源、源、imm8”）。 */
typedef struct OperandList {
    Operand ops[4];
    int n;
} OperandList;

typedef struct {
    size_t start;
    size_t len;
    int sign;
} Term;

/* ---------------- NASM 地址表达式的乘法分配（ADR-0074 D3） ----------------

   NASM 的括号只是分组：`[esi + (eax - 1) * 1]` 与 `[esi + eax - 1]` 编出
   同一串字节（实测 `8A 54 06 FF`）。下面的项切片只认三种形态——单独寄存
   器、`寄存器 * 比例`、常量项——碰不到「带加减的括号组乘常数」，于是报
   AS036。这里在切片之前把这种乘法分配开：

       (eax - 1) * 4  →  eax * 4 - 4
       (bx + si) * 2  →  bx * 2 + si * 2

   只做「常数 × 括号加减组」的分配：带符号名、寄存器乘寄存器、除法一律
   不展开（返回 NULL，交回原路径按旧语义报错），特例不会扩散成通用表达式
   求值器。生成器只在 nasm 方言下、且地址里真的出现这种形状时才跑。 */

typedef struct {
    LangTok *v;
    size_t n;
    size_t cap;
    LangPool *pool;
    bool ovf; /* 目标缓冲不够（估计不足）：整体放弃展开，交回旧路径 */
} FlatBuf;

typedef struct {
    size_t start;
    size_t len;
    int sign;
} FlatTerm;

/* ================================================================
 * 内存操作数编码分析
 * ================================================================ */

typedef struct {
    int mod, rm;
    bool has_sib;
    int sib_scale, sib_index, sib_base;
    int disp_len;
    uint64_t disp;
    bool rex_x, rex_b;
    bool has_reloc;         /* elf64：disp 含符号引用（绝对 disp32） */
    const char *reloc_name; /* 目标符号名（借用表达式原文） */
    int reloc_sec_idx;      /* -1 或节下标（SECTION 符号） */
    const char *reloc_wrt;  /* `wrt ..gotpc` 修饰名（ADR-0090） */
} MemEnc;

/* ================================================================
 * 指令编码
 * ================================================================ */

/* 直接跳转/调用：记录第一趟布局，第二趟回填位移。 */

/* ================================================================
 * 字符串指令与串前缀
 * ================================================================ */

/* String-instruction, alias and SCC suffix types are defined in
 * src/lang_vocab.h (TC-419), which this header includes via lang_asm.h. */

/* 语句级前缀：rep/lock 一族，以及段前缀（ADR-0013）。
 * 段前缀只对「无显式操作数 + 段可超越」的指令开放，见 validate_prefix。 */
typedef enum {
    PFX_NONE,
    PFX_REP,
    PFX_REPE,
    PFX_REPNE,
    PFX_LOCK,
    PFX_ES,
    PFX_CS,
    PFX_SS,
    PFX_DS,
    PFX_FS,
    PFX_GS
} PrefixKind;

/* InsnOpDesc.kind 取值（与生成器 TYPE_WORDS 的 K_* 一致）。 */
enum {
    OPK_VPATH = 0,  /* 寄存器/内存，语义由 reg_w/mem_w 决定 */
    OPK_GPATH = 1,  /* gpr 族：共享宽度语义 */
    OPK_FIXREG = 2, /* 固定寄存器（cl/ax） */
    OPK_ST = 3,
    OPK_ST0 = 4,
    OPK_IMM = 5,
    OPK_KREG = 6,    /* 掩码寄存器 k0..k7（宽度 0 的特殊寄存器） */
    OPK_MMX = 7,     /* MMX 寄存器 mm0..mm7（宽度 0、mmx 标志为真） */
    OPK_SREG = 8,    /* 段寄存器 es/cs/ss/ds（宽度 2、sreg 标志为真） */
    OPK_SFIX = 9,    /* 固定段寄存器（push es 等操作码内置的 FIXED 形式） */
    OPK_FARPTR = 10, /* 远指针立即数 seg:off（两个 16 位常量） */
    OPK_MOFFS = 11,  /* 绝对地址内存（A0–A3：常量 16 位偏移、无 ModRM） */
    OPK_CREG = 12,   /* 控制寄存器 cr0/cr2-cr4/cr8：宽度 0、编码在 ModRM.reg */
    OPK_DREG = 13,   /* 调试寄存器 dr0-dr7：同上 */
    OPK_TREG = 14,   /* 测试寄存器 tr3-tr7：同上（长模式没有这一族） */
    OPK_TMM = 15,    /* tile 寄存器 tmm0..tmm7（宽度 0、tmm 标志为真，AMX） */
    OPK_FIXVEC = 16  /* 固定向量寄存器 xmm0（ADR-0206，只匹配不编码） */
};

/* InsnOpDesc.flags 位（与生成器 TYPE_WORDS 的 F_* 一致）。 */
enum {
    OPF_VEC = 1,         /* 寄存器必须是向量寄存器 */
    OPF_REG_ONLY = 2,    /* 不允许内存 */
    OPF_MEM_ONLY = 4,    /* 不允许寄存器 */
    OPF_FIXED_SRC = 8,   /* 内存必须显式宽度且不参与共享 */
    OPF_NO_BYTE = 16,    /* 拒绝 8 位 */
    OPF_MEM_REQ = 32,    /* 内存缺显式宽度报 MATCH_NEED_SIZE */
    OPF_VEC_ANY = 64,    /* 寄存器必须是向量寄存器（含 zmm） */
    OPF_BCST = 128,      /* 内存必须是 {1toN} 广播形式（EVEX.b） */
    OPF_VSIB = 256,      /* VSIB 内存：变址必须是向量寄存器 */
    OPF_FAR = 512,       /* 必须写 far 操作数修饰符（远间接 m16:N） */
    OPF_NOSHARE = 1024,  /* mem_w 只做宽度校验，不参与共享操作数宽度 */
    OPF_FAR_OK = 2048,   /* far 可写可不写（mfarld：les/lds/lfs 的内存操作数） */
    OPF_MEM_MODE = 4096, /* 远内存宽度随模式（m16:16 / m16:32 / m16:64）：
                          * 显式宽度优先、缺省取模式默认（ADR-0024 §8.3） */
    OPF_SIB = 8192       /* 强制 SIB：无变址也保留 SIB（index=4，
                          * AMX 的 m512sib，ADR-0159 D2） */
};

/* 诊断类别（与生成器 TYPE_WORDS 的 E_* 一致）。 */
enum {
    OPE_IMM8,
    OPE_ST,
    OPE_ST0,
    OPE_AX,
    OPE_MEM,
    OPE_GPR,
    OPE_GPR_RANGE,
    OPE_GPR_REGMEM,
    OPE_GPR_REGMEM_RANGE,
    OPE_GPR_REGMEM_EXPL,
    OPE_VEC,
    OPE_VEC_ANY,
    OPE_VEC_MEM,
    OPE_CL,
    OPE_IMM,
    OPE_VEC_REGMEM,
    OPE_VEC3,
    OPE_KREG,
    OPE_VSIB,
    OPE_MMX,
    OPE_SREG,
    OPE_FARPTR,
    OPE_AL,
    OPE_CREG,
    OPE_DREG,
    OPE_TREG,
    OPE_FIXVEC, /* 固定向量寄存器（xmm0）写错，ADR-0206 */
    OPE_FIXECX, /* 固定 ecx 写错 */
    OPE_FIXEDX  /* 固定 edx 写错 */
};

/* MATCH_NEED_SIZE 的宽度提示（与生成器的 H_* 一致）。 */
enum { OPH_WORD, OPH_TWORD, OPH_BYTE, OPH_DWORD, OPH_DWQ };

/* 「名字 -> 下标」的排序表（ADR-0033 D2/D3）。
 *
 * 两处曾是「每项线性扫全表」：`global` 应用（每个声明扫一遍符号序）与
 * 重定位下标（每个重定位扫一遍全符号表），规模一上来就是二次。改成
 * 「排一次序 + 每项二分」，与 `reg_lookup`（ADR-0029）同一套路。
 * 名字指针借用，不复制；只排临时表，被索引的数组本身顺序不动。 */
typedef struct {
    const char *name;
    uint32_t idx;
} NameIdx;

/* 一个引用位置（ADR-0062）：行 + 列 + 访问类（ADR-0065）。
 * 列号取标识符记号的起始列（1 起）。 */
typedef struct {
    int line;
    int col;
    RefAccess acc;
} XrefPos;

/* 清单的符号表与交叉引用附录（ADR-0028）。数据全部来自第一趟的
 * sym_order 与求值入口记录的 xrefs，不重新求值：
 *   - 符号表按**定义顺序**，value 与语句行地址同算法（org + 段 file_off +
 *     段内偏移）、同宽度（addr_w）；
 *   - 交叉引用只列**有引用的**符号，按首次引用的位置排序，(行, 列) 升序去重
 *     （列号见 ADR-0062）；定义行不算引用。
 * 空表也照常打印表头，读者才能区分「没有符号」与「这一段没输出」。 */
/* 映射到源坐标后的引用位置（ADR-0064 D6）：`col < 0` 表示宏体内、没有列。
 * 访问类（ADR-0065 D5）参与排序：同一映射位置可能有两处不同类的引用
 * （宏体里的读与写共用一个调用点行），次序要确定。 */
typedef struct {
    int line;
    int col;
    RefAccess acc;
} SrcRef;

typedef struct {
    const char *name;
    XrefPos *refs; /* (行, 列) 升序，无重复（由 xrefs 的去重 + 排序键保证） */
    size_t n;
    size_t first_seen; /* 该符号首条引用在 xrefs 里的下标（并列时的次序） */
} XrefAgg;

/* 分组用的排序键：(名字, 行号, 列号)。分组后同名相邻、组内 (行,列) 已升序，
 * 于是「组内去重」与「逐组 qsort」都可以省掉（ADR-0034 D2 / ADR-0062 D4）。 */
typedef struct {
    const char *name;
    int line;
    int col;
    size_t rec; /* xrefs 下标，用于求聚合的 first_seen */
} XrefOrder;

/* ---- lang_asm.c ---- */
void *xmalloc(size_t n);
void *xrealloc(void *p, size_t n);
bool lang_fmt_is_obj(LangAsmFormat f);
bool lang_fmt_is_obj32(LangAsmFormat f);
const char *lang_fmt_name(LangAsmFormat f);
const char *first_unresolved(const Asm *a, const LangExpr *e);
bool asm_body(Asm *a, const LangIrStmt *s, size_t body);
uint64_t stmt_pos(const Asm *a, int sec);
bool expr_refs_extern(const Asm *a, const LangExpr *e);
void lang_asm_spans_free(LangAsmSpans *spans);
bool lang_asm_assemble(const char *file, LangIr *ir, const LangAsmOptions *opt, LangPool *pool,
                       LangObj *obj);

/* ---- lang_asm_parse.c ---- */
bool is_punct(const LangTok *t, const char *text);
bool expr_has_wrt(const LangExpr *e);
bool asm_parse_expr(Asm *a, const LangTok *v, size_t n, LangExpr **out);
bool decode_quoted(Asm *a, const LangTok *t, unsigned char **bytes, size_t *n, char *quote);
bool decode_char_const(Asm *a, const LangTok *t, int64_t *out);
bool split_operands(Asm *a, const LangTok *v, size_t n, size_t start, int line, int col,
                    Slice **out, size_t *out_n);
bool merge_local_refs(Asm *a, const LangTok *v, size_t n, const LangTok **out, size_t *out_n,
                      bool *owned);
bool reg_is_gpr(const RegDef *r);
RefAccess op_access(const Asm *a, const Operand *op);
void operand_free(Operand *op);
int label_name_operand_word(const char *name);
bool parse_operands(Asm *a, const LangIrStmt *s, size_t body, OperandList *out);

/* ---- lang_asm_mem.c ---- */
bool parse_mem(Asm *a, const LangTok *v, size_t n, Operand *op);
bool apply_seg_override(Asm *a, Operand *op, const RegDef *sr, int line, int col);

/* ---- lang_asm_eval.c ---- */
const char *ref_access_text(RefAccess acc);
bool wrt_field(Asm *a, const char *special, bool pc, int width, bool signed_disp, int64_t value,
               uint32_t off, uint32_t *type, int64_t *field, int64_t *addend, int line, int col);
bool asm_parse_int(const Asm *a, const char *s, int64_t *out);
bool asm_eval(Asm *a, const LangExpr *e, int64_t *out, RefAccess acc);
/* #assert 条件求值（ADR-0250 D3）：把已绑定的记号切片解析为表达式并在
 * 断言上下文里求值；条件为假时报 EX071。msg 为 NULL 时用通用文案。 */
bool asm_assert_cond(Asm *a, const LangTok *v, size_t n, const char *msg, int line, int col);
/* Evaluate every #assert IR node after pass 2 (ADR-0250 D3); returns false if
 * any assertion failed. */
bool asm_eval_asserts(Asm *a, const LangIr *ir);
bool eval_write(Asm *a, const LangExpr *e, int64_t *field, bool *has_reloc, const char **name,
                int *sec_idx, RefAccess acc, bool pc_rel, const char **wrt, uint32_t *reloc_hint);
uint32_t reloc_type_for_width(int w);
bool reloc_add(Asm *a, int sec, uint32_t off, uint32_t type, const char *name, int sec_idx,
               int64_t addend, int line, int col);
bool expr_has_symbol(const Asm *a, const LangExpr *e);
bool value_fits(int64_t v, int bits, bool signed_only);
bool disp_fits(int64_t v, int bits);
bool imm8_ext_fits(int64_t v, int width);
int imm_target_width(const Asm *a, int gw);
bool eval_maybe_symbol(Asm *a, const LangExpr *e, int64_t *out, RefAccess acc);
bool check_value(Asm *a, int64_t v, int bits, bool signed_only, int line, int col,
                 const char *what);

/* ---- lang_asm_encode.c ---- */
bool mem_analyze(Asm *a, const Operand *m, MemEnc *me, int disp8_scale, RefAccess acc);
void put8(SBuf *b, unsigned v);
void put_le(SBuf *b, uint64_t v, int n);
bool expect_nops(Asm *a, const char *mn, int got, int want, int line, int col);
bool build_rex(Asm *a, bool w, int reg_field, const Operand *rmop, const MemEnc *me,
               const Operand *ops, int nops, int line, int col, int *rex_out, bool *need_out);
bool want_size_prefix(const Asm *a, int width);
bool emit_modrm(Asm *a, SBuf *b, const Operand *rmop, int reg_field, const MemEnc *me, int line,
                int col);
bool encode_insn(Asm *a, const LangIrStmt *s, size_t body, SBuf *b, bool force_vex, int vex_line,
                 int vex_col);

/* ---- lang_asm_mem_encode.c ---- */
int mode_addr_bits(const Asm *a);
int mem_addr_bits(const Asm *a, const Operand *m);
bool resolve_rip_fixes(Asm *a, SBuf *b, int pfx_len);
bool emit_addr_prefix(Asm *a, const OperandList *ol, SBuf *b);

/* ---- lang_asm_encode_legacy.c ---- */
bool enc_string(Asm *a, OperandList *ol, const StrInsnDef *d, SBuf *b, int line, int col);
bool sse_imm8_operand(Asm *a, const Operand *imm, int line, int col, int64_t *v);
bool xop_imm32_operand(Asm *a, const Operand *imm, const char *mn, int line, int col, int64_t *v);
bool enc_in_out(Asm *a, OperandList *ol, const char *mn, SBuf *b, int line, int col);
bool enc_desc_mem(Asm *a, OperandList *ol, const char *mn, int ext, CpuFeat feat, int want_width,
                  SBuf *b, int line, int col);
bool enc_desc_rm(Asm *a, OperandList *ol, const char *mn, bool map01, int ext, bool allow_wide,
                 SBuf *b, int line, int col);
bool is_vec_reg_any(const Operand *op);
bool is_vec_reg(const Operand *op);
void emit_vex_prefix(SBuf *b, int map, int pp, bool w, int l, int vvvv, bool r, bool x, bool bl);
void emit_xop_prefix(SBuf *b, int map, int pp, bool w, int l, int vvvv, bool r, bool x, bool bl);
bool emit_vex_modrm(Asm *a, SBuf *b, int map, int pp, bool w, int l, int vvvv, int reg_field,
                    const unsigned char *opc, int nopc, const Operand *rm, bool vec_rm,
                    bool kreg_rm, bool tmm_rm, int rm_vec_w, int mem_w, bool xop, bool force_sib,
                    const char *mn, int line, int col);
bool emit_evex_modrm(Asm *a, SBuf *b, int map, int pp, bool w, int ll, int vvvv, int reg_field,
                     const unsigned char *opc, int nopc, const Operand *rm, bool vec_rm,
                     bool kreg_rm, int rm_vec_w, int mem_w, int tuple_n, bool z, int aaa, bool br,
                     const char *mn, int line, int col, int scc, int dfv);
bool emit_legacy_modrm(Asm *a, SBuf *b, int map, int pp, bool w, bool op16, bool op32,
                       int reg_field, unsigned char opc, const Operand *rm, bool vec_rm,
                       bool mmx_rm, int rm_vec_w, int mem_w, const char *mn, int line, int col);

/* ---- lang_asm_names.c ---- */
/* The register/mnemonic name tables moved to src/lang_vocab.c (TC-419); the
 * prefix functions below stay assembler-specific. */
bool prefix_kind(const char *mn, PrefixKind *out);
bool is_seg_prefix(PrefixKind pfx);
const char *prefix_name(PrefixKind pfx);
bool validate_prefix(Asm *a, PrefixKind pfx, const LangTok *mn, const OperandList *ol, int line,
                     int col);
unsigned prefix_byte(PrefixKind pfx);

/* ---- lang_asm_data.c ---- */
int data_width(const char *head);
bool is_data_directive(const char *head);
bool is_wide_data_directive(const char *head);
bool emit_value(Asm *a, int64_t v, int width, const char *dir, int line, int col, bool wrap);
bool emit_data_value(Asm *a, const LangExpr *e, int width, const char *dir, int line, int col,
                     bool wrap);
/* MASM 浮点初值（ADR-0231 B4）：1 已写、0 回退整数路径、-1 已报诊断。 */
int lang_masm_float_value(Asm *a, const LangExpr *e, int width);
void sbuf_fill(SBuf *b, unsigned char v, uint64_t n);
bool check_nobits_write(Asm *a, int line, int col);
bool asm_data(Asm *a, const LangIrStmt *s, size_t body, const char *dir, int width);
bool asm_incbin(Asm *a, const LangIrStmt *s, size_t body);
int res_width(const char *head);
bool is_res_directive(const char *head);
bool asm_res(Asm *a, const LangIrStmt *s, size_t body, const char *dir, int width);
bool asm_align(Asm *a, const LangIrStmt *s, size_t body);
bool asm_alignb(Asm *a, const LangIrStmt *s, size_t body);
bool asm_sectalign(Asm *a, const LangIrStmt *s, size_t body);
bool asm_float_data(Asm *a, const LangIrStmt *s, size_t body, int width, const char *dir);

/* ---- lang_wide_float.c ---- */
/* 浮点字面量 -> 80/128 位 IEEE 位模式（ADR-0199）；解析失败返回 false。 */
bool lang_wide_float_bits(const char *text, int width, bool neg, uint64_t *lo, uint64_t *hi);

/* ---- lang_asm_symbol.c ---- */
int sec_find(const Asm *a, const char *name);
void sec_default_attrs(const char *name, LangSecType *type, uint32_t *flags, uint64_t *align);
int sec_ensure(Asm *a, const char *name);
int sec_current(Asm *a);
const char *local_full_name(Asm *a, const char *local);
bool asm_equ_find(const Asm *a, const char *name, int64_t *out);
void asm_equ_set(Asm *a, const char *name, int64_t value);
int asm86_epoch_find(const Asm *a, const char *name);
void asm86_extra_nop_add(Asm *a, size_t stmt);
bool asm86_extra_nop_has(const Asm *a, size_t stmt);
void asm86_width_set(Asm *a, const char *name, int width);
int asm86_width_find(const Asm *a, const char *name);
void asm86_length_set(Asm *a, const char *name, int64_t length);
int64_t asm86_length_find(const Asm *a, const char *name);
bool asm_name_eq(const Asm *a, const char *x, const char *y);
const LangSymbol *asm_sym_find(const Asm *a, const char *name);
bool masm_assign_bases(Asm *a);
void asm86_far_set(Asm *a, const char *name, int far);
int asm86_far_find(const Asm *a, const char *name);
int asm86_width_of_expr(const Asm *a, const LangExpr *e);
bool asm86_expr_refs_data_label(const Asm *a, const LangExpr *e);
bool asm86_expr_forward_offset(const Asm *a, const LangExpr *e);
bool asm86_indirect_jump_reg(int bits, const char *name);
void asm86_mark_init(Section *s, uint64_t off);
bool define_label(Asm *a, const char *name, int line, int col);
bool nasm_directive_or_prefix_word(const char *w);
unsigned head_prefix_at(const LangTok *v, size_t n, size_t i);
size_t asm_labels(Asm *a, const LangIrStmt *s, bool *ok);
bool decl_find(const DeclEntry *decls, size_t n, const char *name);
bool asm_global_extern(Asm *a, const LangIrStmt *s, size_t body, bool is_global);
bool asm_symbol_type(Asm *a, const LangIrStmt *s, size_t body);
bool asm_validate_decls(Asm *a);
/* ADR-0278 D2: resolve/validate COFF COMDAT declarations after pass 1. */
bool asm_validate_comdat(Asm *a);
/* ADR-0278 D1: true for the tatum dialect (no nasm/masm/asm86 flags). */
bool asm_tatum_dialect(const Asm *a);
bool asm_equ(Asm *a, const LangIrStmt *s, size_t body);
bool masm_assign(Asm *a, const LangIrStmt *s, size_t body);
bool asm_struc(Asm *a, const LangIrStmt *s, size_t body);
bool asm_endstruc(Asm *a, const LangIrStmt *s);
bool asm_istruc(Asm *a, const LangIrStmt *s, size_t body);
bool asm_at(Asm *a, const LangIrStmt *s, size_t body);
bool asm_iend(Asm *a, const LangIrStmt *s);

/* ---- MASM 类型系统（ADR-0231 B4 / TC-331）---- */
MasmType *masm_type_find(const Asm *a, const char *name);
MasmType *masm_type_add(Asm *a, const char *name, MasmTypeKind kind);
const MasmField *masm_field_find(const Asm *a, const MasmType *t, const char *name);
void masm_sym_ty_set(Asm *a, const char *sym, const char *type);
const char *masm_sym_ty_find(const Asm *a, const char *sym);
int64_t masm_type_size(const Asm *a, const char *name);
const char *masm_member_name(Asm *a, const char *type, const char *field);
bool masm_struct_begin(Asm *a, const LangIrStmt *s, size_t body, int kind);
bool masm_struct_field(Asm *a, const LangIrStmt *s, size_t body, const char *dir);
bool masm_struct_end(Asm *a, const LangIrStmt *s, size_t body);
bool masm_record(Asm *a, const LangIrStmt *s, size_t body);
bool masm_typedef(Asm *a, const LangIrStmt *s, size_t body);
bool masm_instance(Asm *a, const LangIrStmt *s, size_t body, const char *type);

/* ---- MASM B5 procedure model (ADR-0231 B5 / TC-364) ---- */
typedef enum {
    MASM_CC_DEFAULT = 0,
    MASM_CC_C,
    MASM_CC_STDCALL,
    MASM_CC_PASCAL,
    MASM_CC_SYSCALL,
    MASM_CC_BASIC,
    MASM_CC_FORTRAN
} MasmCallConv;

typedef struct MasmFrameVar MasmFrameVar;
typedef struct MasmProto MasmProto;

bool masm_proc_begin(Asm *a, const LangIrStmt *s, size_t body);
bool masm_proc_local(Asm *a, const LangIrStmt *s, size_t body);
bool masm_proc_endp(Asm *a, const LangIrStmt *s);
bool masm_proc_ret(Asm *a, const LangIrStmt *s, size_t body);
bool masm_proto_stmt(Asm *a, const LangIrStmt *s, size_t body);
bool masm_invoke_stmt(Asm *a, const LangIrStmt *s, size_t body);
bool masm_ensure_prologue(Asm *a);
const MasmFrameVar *masm_frame_var_find(const Asm *a, const char *name);
bool asm_encode_synthetic(Asm *a, const LangTok *v, size_t n, int line, int col);
bool asm86_def_label(Asm *a, const char *name, int line, int col, int width);
void masm_emit_raw(Asm *a, const uint8_t *buf, size_t len);
bool decl_add(Asm *a, const LangTok *t, bool is_global);
bool asm_group(Asm *a, const LangIrStmt *s, size_t body);

/* ---- MASM Stage 4: HLL, OPTION, SEH (ADR-0237 / TC-366) ---- */
typedef struct MasmHllFrame MasmHllFrame;
bool masm_hll_stmt(Asm *a, const LangIrStmt *s, size_t body, bool *handled);
bool masm_option_stmt(Asm *a, const LangIrStmt *s, size_t body);
bool masm_seh_stmt(Asm *a, const LangIrStmt *s, size_t body, bool *handled);

/* ---- lang_asm_directive.c ---- */
bool cpu_has(const Asm *a, CpuFeat feat);
bool width_needs_i386(const Asm *a, int width);
bool cpu_allows(const Asm *a, CpuFeat feat, const char *mn, int line, int col);
bool reg_cpu_allows(const Asm *a, const RegDef *r, int line, int col);
bool asm_bits(Asm *a, const LangIrStmt *s, size_t body);
bool asm_default(Asm *a, const LangIrStmt *s, size_t body);
bool asm_cpu(Asm *a, const LangIrStmt *s, size_t body);
bool asm86_branch_mnemonic(const char *mn);
bool asm_absolute(Asm *a, const LangIrStmt *s, size_t body);
bool asm_list(Asm *a, const LangIrStmt *s, size_t body);
bool asm_warning(Asm *a, const LangIrStmt *s, size_t body);
bool asm_map(Asm *a, const LangIrStmt *s, size_t body);
void render_map(const Asm *a, const char *output_name, SBuf *out);
bool asm_org(Asm *a, const LangIrStmt *s, size_t body);
bool asm_section(Asm *a, const LangIrStmt *s, size_t body);
/* `reflect start, end`（ADR-0251）：向 .tatum.symtab 追加一条 24 字节记录。 */
bool asm_reflect(Asm *a, const LangIrStmt *s, size_t body);
bool asm86_stmt(Asm *a, const LangIrStmt *s, bool *handled);

/* ---- lang_asm_cfi.c ---- */
/* .cfi_* 指令族（ADR-0282 D2/D3）：产出 ELF .eh_frame。 */
bool lang_asm_cfi_word(const char *w);
bool lang_asm_cfi_stmt(Asm *a, const LangIrStmt *s, size_t body);
bool lang_asm_cfi_finish(Asm *a);
void lang_asm_cfi_free(Asm *a);
/* .eh_frame 节收尾：补齐到 8 的倍数（与 binutils 一致）。 */
void lang_asm_cfi_section_finalize(Asm *a, Section *s);

/* ---- lang_asm_output.c ---- */
void asm_init(Asm *a, const char *file, LangPool *pool, int *branch_near, bool *failed_stmt,
              LangAsmFormat format, int number_overflow, int max_rep, int nasm, int asm86, int masm,
              int compat_asm86, int opt_level, int bin_gap_fill, const char *const *include_dirs,
              int n_include_dirs);
void asm_dispose(Asm *a);
NameIdx *name_idx_build(const LangObjSym *syms, size_t n, bool skip_section, size_t *out_n);
const NameIdx *name_idx_find(const NameIdx *map, size_t n, const char *name);
void render_listing(const Asm *a, const LangIr *ir, SBuf *out);
bool asm86_build_rom(Asm *a, const LangAsmOptions *opt);
void asm_finalize_obj(Asm *a, LangObj *obj);

/* NASM `group` 声明（ADR-0223 D9）：只在 nasm + OMF 下有效。 */
bool asm_group(Asm *a, const LangIrStmt *s, size_t body);

/* ---- MASM Stage 4: HLL, OPTION, SEH (ADR-0237 / TC-366) ---- */
typedef struct MasmHllFrame MasmHllFrame;
bool masm_hll_stmt(Asm *a, const LangIrStmt *s, size_t body, bool *handled);
bool masm_option_stmt(Asm *a, const LangIrStmt *s, size_t body);
bool masm_seh_stmt(Asm *a, const LangIrStmt *s, size_t body, bool *handled);
int asm_group_find(const Asm *a, const char *name);
int asm_group_of_sec(const Asm *a, int sec);

/* NASM `common name size[:align]`（ADR-0223 D11）：只在 nasm + OMF 下有效。 */
bool asm_common(Asm *a, const LangIrStmt *s, size_t body);

#endif /* TATUM_LANG_ASM_INTERNAL_H */
