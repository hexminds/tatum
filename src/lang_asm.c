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
    int64_t  addend;
    char    *name;
    int      sec_idx;
} AsmReloc;

typedef struct {
    char    *name;     /* 段名，拥有所有权 */
    uint64_t size;     /* 第一趟累计的字节数 */
    uint64_t file_off; /* 输出拼接偏移（第二趟开始前分配） */
    SBuf     bytes;    /* 第二趟写出的字节 */
    LangSecType type;            /* 节类型（sh_type 映射） */
    uint32_t    flags;           /* SHF_* 位 */
    uint64_t    attr_align;      /* align 伪指令声明的对齐（2 的幂） */
    uint64_t    max_align;       /* 节内最大数据/指令对齐 */
    bool        attrs_declared;  /* 是否显式声明过节属性 */
    bool        align_declared;  /* 是否显式声明过 `align=`（ADR-0082 D4） */
    /* ASM86 绝对段（ADR-0162 D2/D4）：abs_base 为物理基址（段落值 << 4），
     * absolute 表示该节来自 `SEGMENT AT`。has_init/first_init 记录节内
     * 第一处真实数据/指令的偏移，ROM 映像只复制这一区间。 */
    bool        absolute;
    uint64_t    abs_base;
    bool        has_init;
    uint64_t    first_init;
    AsmReloc   *relocs;          /* 重定位表 */
    size_t      n_relocs, cap_relocs;
} Section;

/* CPU 能力位、CPU 型号表与指令 -> 扩展映射由 lang_cpu_tables.h 提供，
 * 该文件由 tools/gen_cpu_tables.py 生成。 */

/* 直接分支记录：用于第一趟布局后的松弛判定。 */
typedef struct {
    size_t    stmt;   /* 语句下标，对应 branch_near 数组 */
    int       cc;     /* -1：jmp；0..15：jcc 条件码 */
    LangExpr *target; /* 目标表达式，拥有所有权 */
    int       sec;    /* 段下标 */
    uint64_t  off;    /* 段内起始偏移 */
    uint32_t  size;   /* 当前编码长度 */
    bool      expand; /* 目标 cpu 无 i386：放不下时展开成「短跳 + rel16」 */
} BranchRec;

/* 一次引用的访问类（ADR-0065 D2）。数值只用于显示排序与 3 位打包
 * （`InsnForm.acc`），大小关系 R < W < RW < A 是显示次序的一部分。 */
typedef enum {
    REF_ACC_NONE  = 0, /* 该位置不参与（`acc` 里的 0，或操作数不可能是内存） */
    REF_ACC_READ  = 1, /* R：读该内存 */
    REF_ACC_WRITE = 2, /* W：写该内存，且指令不读它 */
    REF_ACC_RW    = 3, /* RW：先读后写 */
    REF_ACC_ADDR  = 4  /* A：只取地址/取值，不访存（lea/立即数/数据/跳转目标） */
} RefAccess;

static const char *ref_access_text(RefAccess acc) {
    switch (acc) {
    case REF_ACC_READ:
        return "R";
    case REF_ACC_WRITE:
        return "W";
    case REF_ACC_RW:
        return "RW";
    case REF_ACC_ADDR:
        return "A";
    default:
        return "?";
    }
}

/* RIP 相对位移回填：编码 ModRM 时指令总长尚未确定（尾随立即数在
 * ModRM 之后写入，lock/rep 前缀在指令体之外），先记下 disp32 在指令
 * 体内的偏移，指令完整拼装后由 resolve_rip_fixes 统一求值回填。 */
typedef struct {
    LangExpr *expr; /* 目标表达式，拥有所有权 */
    size_t    off;  /* 指令体内 disp32 起始偏移 */
    int       line, col;
    RefAccess acc;  /* 该内存操作数的访问类（ADR-0065）：记录的时刻才知道
                     * 它是第几个操作数，回填时刻 `cur_ol` 已经清掉了 */
} RipFix;

/* global/extern 声明项：符号名（拥有所有权）与声明位置（诊断用）。 */
typedef struct {
    char *name;
    int   line, col;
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
    char        *name;
    int          line, col;
    SymAttrKind  kind;
    LangSymType  type;
    LangSymBind  bind;
    LangSymVis   vis;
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
    int      sec;   /* 语句处理完时的当前段；-1 表示尚未进入任何段 */
    uint64_t off;   /* 段内起始偏移 */
    uint64_t size;  /* 该语句在第一趟计入的长度 */
    uint64_t base;  /* 该语句生效的 org 基址 */
    uint64_t b_off; /* 第二趟字节在段缓冲中的起点 */
    uint32_t b_len; /* 第二趟实际写出的字节数 */
    int      kind;  /* LST_KIND_*；清单统计用（ADR-0060 D2） */
} LstRec;

/* 清单交叉引用记录（ADR-0028）：符号完整名 + 引用该符号的语句行号与列号
 * （列号 ADR-0062：取标识符记号的起始列，1 起）+ 访问类（ADR-0065）。
 * 只在 want_list 为真时收集，去重后与趟序无关。 */
typedef struct {
    char     *name; /* 拥有所有权 */
    int       line;
    int       col;
    RefAccess acc; /* ADR-0065 */
} XrefRec;

/* 前向声明：Asm 保存「当前正在发射的指令操作数表」的指针，用于把
 * 访问类按操作数序号摊开（ADR-0065 D4）；完整定义在 parse 一侧。 */
typedef struct OperandList OperandList;

/* 交叉引用去重表的槽（ADR-0034 D1）：开放寻址，键 = (名字指针, 行号)。
 * 名字的副本归 xrefs[] 所有，这里只记指针，不重复分配。 */
typedef struct {
    const char *name; /* NULL = 空槽 */
    uint64_t    hash;
    int         line;
    int         col; /* 填进原来的填充位，槽仍是 24 字节（ADR-0062 D5） */
} XrefSlot;

/* NASM 方言的 `equ` 常量（ADR-0074 D3）：布局期定义，表达式里按纯数值
 * 参与，不产生重定位。名字借用驻留池；数量小，线性查找。 */
typedef struct {
    const char *name;
    int64_t     value;
} AsmEqu;

typedef struct {
    const char *file;
    Section    *secs;
    size_t      n_secs, cap_secs;
    int         cur;        /* 当前段下标；-1 表示尚未进入任何段 */
    uint64_t    org_base;   /* org 设置的起始地址，默认 0 */
    const char *last_label; /* 局部标签归属基，借用驻留池 */
    LangPool   *pool;       /* 文本驻留池（ADR-0037） */
    LangSymtab  syms;
    AsmEqu     *equs;       /* NASM 方言的 `equ` 常量（ADR-0074 D3） */
    size_t      n_equs, cap_equs;
    int         pass;       /* 1 或 2 */
    LangAsmFormat format;   /* 输出格式（elf64 下地址/求值行为不同） */
    int         number_overflow; /* 0 = A 族越界报 AS023 拒收（默认）；
                                  * 1 = 报 AS241 警告并截断（ADR-0068） */
    int         max_rep;    /* `times` 单条语句的重复上限（ADR-0073 D4）：
                             * 与 `%rep`/`#repeat` 共用 `--max-rep` 口径 */
    int         nasm;       /* 非 0：NASM 方言（ADR-0074 D3）。只影响
                             * `equ`、section 空格属性、裸内存默认宽度、
                             * `align` 默认填充与 `d16` 的模式默认。 */
    int         asm86;      /* 非 0：ASM86/MASM 方言（ADR-0162）。影响数字
                             * 解码、裸数据符号的内存默认、绝对段与 OFFSET。 */
    int         compat_asm86; /* 非 0：后端编码兼容（ADR-0162 D3），与
                               * asm86 正交；目前影响 reg,reg 方向位。 */
    int         bin_gap_fill; /* bin/ROM 输出里段内 `org` 空洞的填充字节：
                               * 取 `--rom-fill`，只给 `--rom-size` 时为 0xFF。
                               * 仅 `--compat asm86` 使用（原 ASM86 用 0xFF
                               * 填充 `ORG` 前跳留下的空隙，见 1982 BIOS）。 */
    int         asm86_branch; /* 当前指令是直接分支/调用：裸标识符按立即数
                               * 而不是内存操作数解析（ADR-0162 D2）。 */
    int         asm86_no_width; /* 当前指令（lds/les）不从符号推导内存宽度：
                                 * 远指针宽度由目的寄存器决定。 */
    /* ASM86 符号宽度（DB=1/DW=2/DD=4、LABEL BYTE/WORD/DWORD）：裸符号
     * 作内存操作数时用它选择 8/16 位形式（`CMP MFG_TST,1`）。名字借用
     * 驻留池，数量小，线性查找。 */
    struct {
        const char *name;
        int         width;
    } *sym_w;
    size_t      n_sym_w, cap_sym_w;
    /* `LABEL FAR/NEAR` 的远近属性（ADR-0163）：直接 `JMP/CALL` 到同段的
     * FAR 标签时发 `EA/9A` 绝对远分支。名字借用驻留池，线性查找。 */
    struct {
        const char *name;
        int         far;
    } *sym_far;
    size_t      n_sym_far, cap_sym_far;
    /* PROC/ENDP 远近栈：`RET` 在 FAR 过程里编成 RETF（ADR-0162 D2）。
     * ASM86 允许 NEAR 过程嵌套在另一个过程里。 */
    struct {
        const char *name;
        int         far;
    } proc[32];
    int         proc_depth;
    /* ASM86 相位布局（ADR-0162 D3，仅 --compat asm86）：标签定义时的
     * PROC/ENDP 序号；前向 `JMP` 只有在不跨 PROC/ENDP 时才用
     * `EB rel8 + NOP` 填充到近分支长度。名字借用驻留池。 */
    int         proc_epoch;
    struct {
        const char *name;
        int         epoch;
    } *lbl_epoch;
    size_t      n_lbl_epoch, cap_lbl_epoch;
    /* 前向 `JMP` 的相位候选：语句下标、目标标签、语句处的 PROC 序号。 */
    struct {
        size_t      stmt;
        const char *name;
        int         epoch;
    } *phase;
    size_t      n_phase, cap_phase;
    /* 前向 `OFFSET` 的相位补偿（原 ASM86 行为，TC-222 后续）：
     * `MOV <非 AX 寄存器>, OFFSET <前向标签>` 之后多写一个 `nop`。
     * 依据是 1981/1982 两版 BIOS 的逐字节对照：`MOV SI/DI/BP/SP,OFFSET`
     * 都有该 `nop`，唯一例外是 `MOV AX,OFFSET D11`（无）；内存目的
     * （`MOV var,OFFSET …`）也没有。第一趟登记语句，第二趟据此补字节。 */
    int         nop_after;     /* 当前指令要求尾随 0x90（第一趟判定） */
    size_t     *extra_nop;
    size_t      n_extra_nop, cap_extra_nop;
    int         default_mode; /* NASM `default rel|abs`：-1 未声明、
                               * 0 abs、1 rel（ADR-0083 D2） */
    /* `incbin` 的文件搜索目录（ADR-0085 D4），借用调用方数组。 */
    const char *const *include_dirs;
    int         n_include_dirs;

    /* NASM `struc` 一族（TC-109 / ADR-0074 D8）：绝对偏移定义上下文。
     * NASM 用 `[absolute N]` 实现，tatum 没有绝对段，改用已有的 equ 常量表
     * ——成员值是纯数值，表达式求值不用改。不嵌套（详见 asm_struc 上方
     * 注释），数组只留一位；留成数组是为了让 `struc_depth` 的读法统一。 */
    struct {
        const char *name;  /* 结构名（同时是 equ 名），借用驻留池 */
        int64_t     base;  /* 起始偏移（struc NAME, base，缺省 0） */
        int64_t     off;   /* 当前绝对偏移 */
        int         sec;   /* 进入前的段下标（-1 = 尚未进段），endstruc 恢复 */
    } struc[1];
    int         struc_depth;

    /* `istruc`/`at`/`iend`：正在实例化的结构与起点（段内偏移）。 */
    bool        in_istruc;
    const char *istruc_name;   /* 结构名（借用驻留池） */
    int64_t     istruc_base;   /* 结构名对应的绝对基值 */
    int64_t     istruc_size;   /* `NAME_size` 的值 */
    uint64_t    istruc_start;  /* 实例化起点（段内偏移） */
    int         bits;       /* 代码位宽：16 或 64，由 bits 伪指令设置
                             * （默认 64）。16 位模式下默认操作数为 16、
                             * 地址按 16 位组合寄存器编码。 */

    /* 第一趟按定义/声明顺序收集的符号（finalize 时映射为 LangObj.syms） */
    LangObjSym   *sym_order;
    size_t        n_sym_order, cap_sym_order;

    /* global/extern 声明（第一趟收集；校验在第一趟末） */
    DeclEntry   *global_decls, *extern_decls;
    size_t       n_globals, cap_globals;
    size_t       n_externs, cap_externs;

    /* `type` 指令声明（ADR-0046；同一时机收集与校验） */
    TypeDecl    *type_decls;
    size_t       n_types, cap_types;

    bool        seen_org;
    bool        seen_stmt;  /* 已处理过汇编语句（org 位置检查用） */

    bool        cpu_restricted; /* 是否由 cpu 伪指令限制能力 */
    CpuFeat     cpu_feat;       /* 当前允许的指令集扩展位 */
    const char *cpu_name;       /* 当前 cpu 名（静态表项或 "all"） */

    int        *branch_near; /* 每条语句的分支布局：0 = rel8，1 = 近分支
                              * （rel16/rel32），2 = 展开（短跳 + rel16，
                              * 仅无 i386 的 cpu） */
    /* 每条语句第一趟是否已报过错（nstmt 项，与 branch_near 同批分配）。
     * 第二趟据此跳过已报错的语句，避免同一条错误重复输出（ADR-0039 D5）。 */
    bool       *failed_stmt;
    size_t      cur_index;   /* 当前语句下标（编码分支时使用） */
    bool        collect_branches; /* 第一趟布局时收集 BranchRec */
    BranchRec  *branches;
    size_t      n_branches, cap_branches;

    /* 松弛阶段求值分支目标时覆盖 `$` 的当前位置（BranchRec 偏移） */
    int64_t     cur_override;
    bool        has_cur_override;

    /* 第二趟编码期间积累的 RIP 相对位移回填项 */
    RipFix     *rip_fixes;
    size_t      n_rip_fixes, cap_rip_fixes;

    /* 清单记录：want_list 为真时按语句下标一一对应（ir->n 项） */
    bool        want_list;
    LstRec     *list;
    /* 当前语句的类别（ADR-0060 D3）：`asm_stmt_inner()` 的分派点写，
     * `asm_stmt()` 读完存进 `LstRec.kind`。 */
    int         cur_kind;

    /* 清单的交叉引用（ADR-0028）：符号求值入口在 want_list 时追加，
     * (名字, 行号) 去重；渲染时按符号聚合（符号表另走 sym_order）。
     * 去重走开放寻址表（ADR-0034 D1），不开 -l 时不分配。 */
    XrefRec   *xrefs;
    size_t     n_xrefs, cap_xrefs;
    XrefSlot  *xref_slots;    /* 长度 xref_nbuckets（2 的幂），空槽 name == NULL */
    size_t     xref_nbuckets;
    /* 当前正在发射的指令（ADR-0065 D4）：操作数表指针 + 形式的访问串，
     * `op_access()` 靠指针差把操作数序号还原出来。`emit_insn_form()`
     * 入口设置，`asm_stmt_inner()` 每条语句清空——离开指令发射后一律
     * 按 `A`（取地址/取值）记，数据伪指令与分支目标都用这个默认。 */
    const OperandList *cur_ol;
    unsigned short     cur_acc;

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
    /* APX SCC（ADR-0196）：`ccmp`/`ctest` 的条件码来自助记符后缀，
     * DFV 来自第一个 `{dfv=...}` 或常量 spec4。三者都是语句级编码
     * 字段，不进入操作数表；`asm_body()` 每句开头重置。 */
    int           enc_scc;      /* 0..15；-1 表示该助记符不是 ccmp/ctest */
    unsigned char enc_dfv;      /* 0..15，位序 OF,SF,ZF,CF */
    unsigned char enc_dfv_set;
    const char   *enc_mn;       /* 诊断用助记符原文（别名不退回基础名） */
} Asm;

static void *xmalloc(size_t n) {
    void *p = malloc(n ? n : 1);
    if (!p) {
        diag_oom();
    }
    return p;
}

static void *xrealloc(void *p, size_t n) {
    void *r = realloc(p, n ? n : 1);
    if (!r) {
        diag_oom();
    }
    return r;
}

static bool is_punct(const LangTok *t, const char *text) {
    return t->kind == LANG_TOK_PUNCT && strcmp(t->text, text) == 0;
}

/* 表达式入口（ADR-0090 D1）：nasm 方言在**汇编层**识别后缀 `wrt NAME`，
 * 默认方言继续走原解析器（因此仍是 PA006）。这里不碰 lang_parser.c：
 * `wrt` 不是语言级运算符，只是 NASM 给对象格式的重定位修饰。 */
static bool asm_parse_expr(Asm *a, const LangTok *v, size_t n, LangExpr **out) {
    *out = NULL;
    if (a->asm86) {
        return lang_parse_expr_tokens_asm86(a->file, v, n, out);
    }
    if (!a->nasm) {
        return lang_parse_expr_tokens(a->file, v, n, out);
    }

    int par = 0, brk = 0, brace = 0;
    size_t w = n;
    for (size_t i = 0; i < n; i++) {
        if (is_punct(&v[i], "(")) {
            par++;
        } else if (is_punct(&v[i], ")")) {
            if (par > 0) {
                par--;
            }
        } else if (is_punct(&v[i], "[")) {
            brk++;
        } else if (is_punct(&v[i], "]")) {
            if (brk > 0) {
                brk--;
            }
        } else if (is_punct(&v[i], "{")) {
            brace++;
        } else if (is_punct(&v[i], "}")) {
            if (brace > 0) {
                brace--;
            }
        } else if (par == 0 && brk == 0 && brace == 0 &&
                   v[i].kind == LANG_TOK_IDENT &&
                   strcmp(v[i].text, "wrt") == 0) {
            w = i;
        }
    }
    if (w == n) {
        return lang_parse_expr_tokens(a->file, v, n, out);
    }
    if (w == 0 || w + 2 != n || v[w + 1].kind != LANG_TOK_IDENT) {
        diag_error_c_at("AS256", a->file, v[w].line, v[w].col,
                        "invalid 'wrt' modifier");
        return false;
    }

    LangExpr *lhs = NULL;
    if (!lang_parse_expr_tokens(a->file, v, w, &lhs)) {
        return false;
    }
    LangExpr *e = (LangExpr *)xmalloc(sizeof *e);
    memset(e, 0, sizeof *e);
    e->kind  = LANG_EXPR_WRT;
    e->line  = v[w].line;
    e->col   = v[w].col;
    e->u.wrt.special = v[w + 1].text; /* 借用记号池 */
    e->u.wrt.expr    = lhs;
    *out = e;
    return true;
}

/* 表达式里是否带 `wrt` 修饰（ADR-0090）。解析期用它决定无基址 `[sym]`
 * 的默认寻址：NASM 的隐式默认是绝对，tatum 对象格式默认相对，带 `wrt`
 * 时必须跟 NASM 一致（否则 `mov eax,[sym wrt ..gotpc]` 编码都不同）。 */
static bool expr_has_wrt(const LangExpr *e) {
    if (!e) {
        return false;
    }
    switch (e->kind) {
    case LANG_EXPR_WRT:
        return true;
    case LANG_EXPR_UNARY:
        return expr_has_wrt(e->u.unary.operand);
    case LANG_EXPR_BINARY:
        return expr_has_wrt(e->u.binary.lhs) ||
               expr_has_wrt(e->u.binary.rhs);
    default:
        return false;
    }
}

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

static int wrt_kind(const char *special) {
    if (strcmp(special, "..gotpc") == 0) {
        return WRT_KIND_GOTPC;
    }
    if (strcmp(special, "..gotoff") == 0) {
        return WRT_KIND_GOTOFF;
    }
    if (strcmp(special, "..got") == 0) {
        return WRT_KIND_GOT;
    }
    if (strcmp(special, "..plt") == 0) {
        return WRT_KIND_PLT;
    }
    if (strcmp(special, "..sym") == 0) {
        return WRT_KIND_SYM;
    }
    return WRT_KIND_NONE;
}

static bool nasm_wrt_check(Asm *a, const char *special, int line, int col) {
    if (wrt_kind(special) == WRT_KIND_NONE) {
        diag_error_c_at("AS256", a->file, line, col,
                        "unsupported 'wrt' special symbol '%s'", special);
        return false;
    }
    if (a->format != LANG_FMT_ELF32 && a->format != LANG_FMT_ELF64) {
        diag_error_c_at("AS256", a->file, line, col,
                        "'wrt %s' requires elf32 or elf64 output", special);
        return false;
    }
    return true;
}

static uint32_t reloc_type_for_width(int width);

/* `wrt` 的字段/加数口径（ADR-0090 D3、ADR-0092 D2–D6，判据来自 NASM 3.02
 * 实测）。`width` 是目标字段宽度（字节），`pc` 是 PC 相对上下文，
 * `signed_disp` 标记 ELF64 的 32 位有符号位移（`[abs]`/`lea`）。
 * 成功时写 `*type`/`*field`/`*addend`；不合法的组合报 AS256 并返回 false。 */
static bool wrt_field(Asm *a, const char *special, bool pc, int width,
                      bool signed_disp, int64_t value, uint32_t off,
                      uint32_t *type, int64_t *field, int64_t *addend,
                      int line, int col) {
    bool elf32 = a->format == LANG_FMT_ELF32;
    *field  = value;
    *addend = value;
    switch (wrt_kind(special)) {
    case WRT_KIND_GOTPC:
        if (width != 4) {
            diag_error_c_at("AS256", a->file, line, col,
                            "'wrt ..gotpc' requires a 32-bit field");
            return false;
        }
        if (pc) {
            *type   = LANG_R_X86_64_GOTPCREL;
            *addend = value - 4;
            return true;
        }
        *type   = LANG_R_X86_64_GOTPC32;
        *addend = value + (int64_t)off;
        if (elf32) {
            *field = value + (int64_t)off; /* REL：加数就在字段里 */
        } else {
            *field = 0; /* RELA：字段清零 */
        }
        return true;
    case WRT_KIND_GOTOFF:
        if (pc) {
            diag_error_c_at("AS256", a->file, line, col,
                            "ELF format cannot produce PC-relative "
                            "'wrt ..gotoff' references");
            return false;
        }
        if (elf32) {
            if (width != 4) {
                diag_error_c_at("AS256", a->file, line, col,
                                "'wrt ..gotoff' requires a 32-bit field "
                                "in elf32");
                return false;
            }
            *type   = LANG_R_ELF32_GOTOFF;
            *addend = value;
            return true;
        }
        if (width != 8) {
            diag_error_c_at("AS256", a->file, line, col,
                            "'wrt ..gotoff' requires a 64-bit field in elf64");
            return false;
        }
        *type   = LANG_R_X86_64_GOTOFF64;
        *field  = 0;
        *addend = value;
        return true;
    case WRT_KIND_GOT:
        if (pc) {
            if (elf32) {
                diag_error_c_at("AS256", a->file, line, col,
                                "ELF32 format cannot produce PC-relative "
                                "'wrt ..got' references");
                return false;
            }
            if (width != 4) {
                diag_error_c_at("AS256", a->file, line, col,
                                "'wrt ..got' requires a 32-bit field here");
                return false;
            }
            *type   = LANG_R_X86_64_GOTPCREL;
            *addend = value - 4;
            return true;
        }
        if (width == 4) {
            *type = LANG_R_X86_64_GOT32;
        } else if (width == 8 && !elf32) {
            *type = LANG_R_X86_64_GOT64;
        } else {
            diag_error_c_at("AS256", a->file, line, col,
                            "'wrt ..got' requires a 32-bit field%s",
                            elf32 ? "" : " or a 64-bit field");
            return false;
        }
        if (!elf32) {
            *field = 0; /* RELA */
        }
        return true;
    case WRT_KIND_PLT:
        if (!pc) {
            diag_error_c_at("AS256", a->file, line, col,
                            "ELF format cannot produce non-PC-relative "
                            "'wrt ..plt' references");
            return false;
        }
        if (width != 4) {
            diag_error_c_at("AS256", a->file, line, col,
                            "'wrt ..plt' requires a 32-bit field");
            return false;
        }
        *type   = elf32 ? LANG_R_ELF32_PLT32 : LANG_R_X86_64_PLT32;
        *addend = value - 4;
        if (elf32) {
            *field = value - 4; /* REL */
        } else {
            *field = 0; /* RELA */
        }
        return true;
    case WRT_KIND_SYM:
        if (pc) {
            diag_error_c_at("AS256", a->file, line, col,
                            "'wrt ..sym' requires a non-PC-relative field");
            return false;
        }
        if (width == 8 && elf32) {
            diag_error_c_at("AS256", a->file, line, col,
                            "'wrt ..sym' requires a 32-bit or narrower field "
                            "in elf32");
            return false;
        }
        if (width != 1 && width != 2 && width != 4 && width != 8) {
            diag_error_c_at("AS256", a->file, line, col,
                            "'wrt ..sym' requires a 1/2/4/8-byte field");
            return false;
        }
        *type = (width == 4 && signed_disp && !elf32)
                    ? LANG_R_X86_64_32S
                    : reloc_type_for_width(width);
        if (!elf32) {
            *field = 0; /* RELA */
        }
        return true;
    default:
        diag_error_c_at("AS256", a->file, line, col,
                        "unsupported 'wrt' special symbol '%s'", special);
        return false;
    }
}

/* ================================================================
 * 段管理
 * ================================================================ */

static int sec_find(const Asm *a, const char *name) {
    for (size_t i = 0; i < a->n_secs; i++) {
        if (strcmp(a->secs[i].name, name) == 0) {
            return (int)i;
        }
    }
    return -1;
}

/* 是否对象模式（elf64 / win64）。对象模式的共同点是：允许未定义符号，
 * 未解析的引用要转成重定位，`org` 与 `global`/`extern` 之外的 flat-binary
 * 语义不适用。判据挂「是不是对象格式」而不是具体格式，新增格式（ADR-0045）
 * 才不会漏掉某一处。 */
static bool lang_fmt_is_obj(LangAsmFormat f) {
    return f != LANG_FMT_BIN;
}

/* 32 位对象格式（ADR-0048）：位宽、`[sym]` 语义与重定位表都与 64 位一套
 * 不同，凡是要按位宽分派的判断都走这里。 */
static bool lang_fmt_is_obj32(LangAsmFormat f) {
    return f == LANG_FMT_ELF32 || f == LANG_FMT_WIN32 ||
           f == LANG_FMT_MACHO32;
}

/* 供清单与诊断使用的格式名。 */
static const char *lang_fmt_name(LangAsmFormat f) {
    switch (f) {
    case LANG_FMT_ELF64:
        return "elf64";
    case LANG_FMT_WIN64:
        return "win64";
    case LANG_FMT_MACHO64:
        return "macho64";
    case LANG_FMT_ELF32:
        return "elf32";
    case LANG_FMT_WIN32:
        return "win32";
    case LANG_FMT_MACHO32:
        return "macho32";
    default:
        return "bin";
    }
}

/* 公认默认属性（D5）：.text→exec+alloc、.data→write+alloc、
 * .bss→nobits+write+alloc；其余 alloc/progbits/noexec/nowrite/align=1。
 * 默认对齐按节的用途给下限（ADR-0031 D6）：`.text` 16（函数入口与
 * 指令块的通行约定，NASM 3.02 同值）、`.data`/`.rodata`/`.bss` 8
 * （保证 `dq` 与 SSE 对齐访存落在自然边界上；NASM 的 `.data` 只给 4，
 * 本仓刻意更保守）。显式 `align=` 仍是独立的属性声明，最终取
 * `max(attr_align, max_align)`。 */
static void sec_default_attrs(const char *name, LangSecType *type,
                              uint32_t *flags, uint64_t *align) {
    *type = LANG_SEC_PROGBITS;
    *flags = ELF64_SHF_ALLOC;
    *align = 1;
    if (strcmp(name, ".text") == 0) {
        *flags |= ELF64_SHF_EXECINSTR;
        *align = 16;
    } else if (strcmp(name, ".data") == 0) {
        *flags |= ELF64_SHF_WRITE;
        *align = 8;
    } else if (strcmp(name, ".bss") == 0) {
        *type = LANG_SEC_NOBITS;
        *flags |= ELF64_SHF_WRITE;
        *align = 8;
    } else if (strcmp(name, ".rodata") == 0) {
        *align = 8;
    }
}

static int sec_ensure(Asm *a, const char *name) {
    int idx = sec_find(a, name);
    if (idx >= 0) {
        return idx;
    }
    if (a->n_secs == a->cap_secs) {
        size_t  ncap = a->cap_secs ? a->cap_secs * 2 : 8;
        Section *nv = (Section *)xrealloc(a->secs, ncap * sizeof *nv);
        a->secs = nv;
        a->cap_secs = ncap;
    }
    Section *s = &a->secs[a->n_secs];
    s->name = (char *)xmalloc(strlen(name) + 1);
    strcpy(s->name, name);
    s->size = 0;
    s->file_off = 0;
    sbuf_init(&s->bytes);
    if (lang_fmt_is_obj(a->format)) {
        LangSecType stype;
        uint32_t    sflags;
        uint64_t    salign;
        sec_default_attrs(name, &stype, &sflags, &salign);
        s->type = stype;
        s->flags = sflags;
        s->attr_align = salign;
    } else if (a->nasm) {
        /* ADR-0082 D2/D3：NASM bin 的初始 .text 与按需节有自己的默认
         * 属性——默认对齐 4，.bss 是 nobits（不写进文件）。 */
        s->type = strcmp(name, ".bss") == 0 ? LANG_SEC_NOBITS
                                            : LANG_SEC_PROGBITS;
        s->flags = ELF64_SHF_ALLOC;
        if (strcmp(name, ".data") == 0 || strcmp(name, ".bss") == 0) {
            s->flags |= ELF64_SHF_WRITE;
        } else if (strcmp(name, ".text") == 0) {
            s->flags |= ELF64_SHF_EXECINSTR;
        }
        s->attr_align = 4;
    } else {
        /* tatum 方言的 bin 模式无节属性：保持 flat binary 旧行为。 */
        s->type = LANG_SEC_PROGBITS;
        s->flags = ELF64_SHF_ALLOC;
        s->attr_align = 1;
    }
    s->max_align = 1;
    s->attrs_declared = false;
    s->align_declared = false;
    s->absolute = false;
    s->abs_base = 0;
    s->has_init = false;
    s->first_init = 0;
    s->relocs = NULL;
    s->n_relocs = s->cap_relocs = 0;
    return (int)a->n_secs++;
}

/* 返回当前段下标；尚未进入任何段时创建默认段 .text。 */
static int sec_current(Asm *a) {
    if (a->cur < 0) {
        a->cur = sec_ensure(a, ".text");
    }
    return a->cur;
}

/* ================================================================
 * 标签
 * ================================================================ */

/* 归属基直接指向记号文本（已在池里），不再复制。 */
static void set_last_label(Asm *a, const char *name) { a->last_label = name; }

/* 「基.成员」拼名并驻留进池；返回借用指针，不释放。局部标签
 * （`主标.局部`）与 struc 成员（`结构.成员`）共用这一条。 */
static const char *dotted_name(Asm *a, const char *base, const char *member) {
    size_t len = strlen(base) + 1 + strlen(member);
    char  *buf = (char *)xmalloc(len + 1);
    snprintf(buf, len + 1, "%s.%s", base, member);
    const char *full = lang_pool_intern(a->pool, buf, len);
    free(buf);
    return full;
}

/* 组装「归属基.局部名」的完整名；返回借用指针，不释放。 */
static const char *local_full_name(Asm *a, const char *local) {
    return dotted_name(a, a->last_label, local);
}

/* NASM 方言 `equ` 常量表（ADR-0074 D3）：查找命中返回 true 并给出数值。
 * 放在符号表之前判——`equ` 名字不进 LangSymtab，二者的命名空间在 NASM
 * 里是同一个，这里按「先常量后标签」处理，重复定义由 NASM 侧报错。 */
static bool asm_equ_find(const Asm *a, const char *name, int64_t *out) {
    for (size_t i = 0; i < a->n_equs; i++) {
        if (strcmp(a->equs[i].name, name) == 0) {
            *out = a->equs[i].value;
            return true;
        }
    }
    return false;
}

/* 定义或更新 `equ` 常量。两趟都会走到：第一趟建立，第二趟用新算出的值
 * 覆盖（同一表达式，值必然相同；覆盖比「第二趟跳过」更省一次分支）。 */
static void asm_equ_set(Asm *a, const char *name, int64_t value) {
    for (size_t i = 0; i < a->n_equs; i++) {
        if (strcmp(a->equs[i].name, name) == 0) {
            a->equs[i].value = value;
            return;
        }
    }
    if (a->n_equs == a->cap_equs) {
        size_t  ncap = a->cap_equs ? a->cap_equs * 2 : 8;
        AsmEqu *nv = (AsmEqu *)xrealloc(a->equs, ncap * sizeof *nv);
        a->equs = nv;
        a->cap_equs = ncap;
    }
    a->equs[a->n_equs].name =
        lang_pool_intern(a->pool, name, strlen(name));
    a->equs[a->n_equs].value = value;
    a->n_equs++;
}

/* 记录标签定义时的 PROC/ENDP 序号（仅 ASM86 相位布局用）。 */
static void asm86_epoch_set(Asm *a, const char *name, int epoch) {
    for (size_t i = 0; i < a->n_lbl_epoch; i++) {
        if (strcmp(a->lbl_epoch[i].name, name) == 0) {
            a->lbl_epoch[i].epoch = epoch;
            return;
        }
    }
    if (a->n_lbl_epoch == a->cap_lbl_epoch) {
        size_t ncap = a->cap_lbl_epoch ? a->cap_lbl_epoch * 2 : 8;
        a->lbl_epoch = xrealloc(a->lbl_epoch, ncap * sizeof *a->lbl_epoch);
        a->cap_lbl_epoch = ncap;
    }
    a->lbl_epoch[a->n_lbl_epoch].name =
        lang_pool_intern(a->pool, name, strlen(name));
    a->lbl_epoch[a->n_lbl_epoch].epoch = epoch;
    a->n_lbl_epoch++;
}

/* -1 = 尚未定义（前向引用）。 */
static int asm86_epoch_find(const Asm *a, const char *name) {
    for (size_t i = 0; i < a->n_lbl_epoch; i++) {
        if (strcmp(a->lbl_epoch[i].name, name) == 0) {
            return a->lbl_epoch[i].epoch;
        }
    }
    return -1;
}

/* 记录标签定义时的 epoch（define_label 内调用）。 */
static void asm86_note_label(Asm *a, const char *name) {
    if (a->asm86) {
        asm86_epoch_set(a, name, a->proc_epoch);
    }
}

/* 前向 `OFFSET` 相位补偿的语句表（TC-222）：登记与查询需要尾随 `nop`
 * 的语句下标。数量很小，线性查找即可。 */
static void asm86_extra_nop_add(Asm *a, size_t stmt) {
    if (a->n_extra_nop == a->cap_extra_nop) {
        size_t ncap = a->cap_extra_nop ? a->cap_extra_nop * 2 : 8;
        a->extra_nop = xrealloc(a->extra_nop, ncap * sizeof *a->extra_nop);
        a->cap_extra_nop = ncap;
    }
    a->extra_nop[a->n_extra_nop++] = stmt;
}

static bool asm86_extra_nop_has(const Asm *a, size_t stmt) {
    for (size_t k = 0; k < a->n_extra_nop; k++) {
        if (a->extra_nop[k] == stmt) {
            return true;
        }
    }
    return false;
}

/* `DB/DW/DD` 标签与 `LABEL BYTE/WORD/
 * DWORD` 记录宽度，裸符号作内存操作数时用它选择 8/16 位形式。名字借用
 * 驻留池。 */
static void asm86_width_set(Asm *a, const char *name, int width) {
    for (size_t i = 0; i < a->n_sym_w; i++) {
        if (strcmp(a->sym_w[i].name, name) == 0) {
            a->sym_w[i].width = width;
            return;
        }
    }
    if (a->n_sym_w == a->cap_sym_w) {
        size_t ncap = a->cap_sym_w ? a->cap_sym_w * 2 : 8;
        a->sym_w = xrealloc(a->sym_w, ncap * sizeof *a->sym_w);
        a->cap_sym_w = ncap;
    }
    a->sym_w[a->n_sym_w].name = lang_pool_intern(a->pool, name, strlen(name));
    a->sym_w[a->n_sym_w].width = width;
    a->n_sym_w++;
}

static int asm86_width_find(const Asm *a, const char *name) {
    for (size_t i = 0; i < a->n_sym_w; i++) {
        if (strcmp(a->sym_w[i].name, name) == 0) {
            return a->sym_w[i].width;
        }
    }
    return 0;
}

/* `LABEL FAR/NEAR` 属性（ADR-0163）：far 标签的直接分支发 `EA/9A`。 */
static void asm86_far_set(Asm *a, const char *name, int far) {
    for (size_t i = 0; i < a->n_sym_far; i++) {
        if (strcmp(a->sym_far[i].name, name) == 0) {
            a->sym_far[i].far = far;
            return;
        }
    }
    if (a->n_sym_far == a->cap_sym_far) {
        size_t ncap = a->cap_sym_far ? a->cap_sym_far * 2 : 8;
        a->sym_far = xrealloc(a->sym_far, ncap * sizeof *a->sym_far);
        a->cap_sym_far = ncap;
    }
    a->sym_far[a->n_sym_far].name =
        lang_pool_intern(a->pool, name, strlen(name));
    a->sym_far[a->n_sym_far].far = far;
    a->n_sym_far++;
}

static int asm86_far_find(const Asm *a, const char *name) {
    for (size_t i = 0; i < a->n_sym_far; i++) {
        if (strcmp(a->sym_far[i].name, name) == 0) {
            return a->sym_far[i].far;
        }
    }
    return 0;
}

/* 表达式里第一个可定宽符号的宽度（`NMI_PTR+2` 取 NMI_PTR 的 WORD）。 */
static int asm86_width_of_expr(const Asm *a, const LangExpr *e) {
    if (!e) {
        return 0;
    }
    switch (e->kind) {
    case LANG_EXPR_IDENT:
        return asm86_width_find(a, e->u.text);
    case LANG_EXPR_UNARY:
        return asm86_width_of_expr(a, e->u.unary.operand);
    case LANG_EXPR_BINARY: {
        int w = asm86_width_of_expr(a, e->u.binary.lhs);
        return w ? w : asm86_width_of_expr(a, e->u.binary.rhs);
    }
    default:
        return 0;
    }
}

/* ASM86 里裸数据符号（含 `符号+常量`）是内存操作数，而不是立即数；
 * `EQU`/段名求出的常量仍按立即数，`OFFSET`/`SEG` 取地址也按立即数
 * （ADR-0162 D2）。用于把 `MOV AL,NEC_STATUS+3` 认成内存读。 */
static bool asm86_expr_refs_data_label(const Asm *a, const LangExpr *e) {
    if (!e) {
        return false;
    }
    switch (e->kind) {
    case LANG_EXPR_IDENT: {
        int64_t v;
        return !asm_equ_find(a, e->u.text, &v);
    }
    case LANG_EXPR_UNARY:
        if (strcasecmp(e->u.unary.op, "offset") == 0 ||
            strcasecmp(e->u.unary.op, "seg") == 0) {
            return false;
        }
        return asm86_expr_refs_data_label(a, e->u.unary.operand);
    case LANG_EXPR_BINARY:
        return asm86_expr_refs_data_label(a, e->u.binary.lhs) ||
               asm86_expr_refs_data_label(a, e->u.binary.rhs);
    default:
        return false;
    }
}

/* 表达式里是否含 `OFFSET <尚未定义的标签>`（可嵌套在 `+常量` 里，
 * `OFFSET VECTOR_TABLE+16`）。用于前向 `OFFSET` 的相位补字节。 */
static bool asm86_expr_forward_offset(const Asm *a, const LangExpr *e) {
    if (!e) {
        return false;
    }
    if (e->kind == LANG_EXPR_UNARY) {
        if (strcmp(e->u.unary.op, "offset") == 0 &&
            e->u.unary.operand->kind == LANG_EXPR_IDENT &&
            asm86_epoch_find(a, e->u.unary.operand->u.text) < 0) {
            return true;
        }
        return asm86_expr_forward_offset(a, e->u.unary.operand);
    }
    if (e->kind == LANG_EXPR_BINARY) {
        return asm86_expr_forward_offset(a, e->u.binary.lhs) ||
               asm86_expr_forward_offset(a, e->u.binary.rhs);
    }
    return false;
}

/* ASM86：`jmp`/`call` 的单操作数里只有 16 位通用寄存器是间接跳转，
 * 其余同名记号（如 K1，在 tatum 里是 AVX-512 掩码寄存器）应被当作
 * 标签符号。 */
static bool asm86_indirect_jump_reg(const char *name) {
    static const char *const R[] = {"ax", "bx", "cx", "dx",
                                    "sp", "bp", "si", "di", NULL};
    for (size_t i = 0; R[i]; i++) {
        if (strcasecmp(name, R[i]) == 0) {
            return true;
        }
    }
    return false;
}


/* 记录节内第一处真实字节的位置（`?` 与 `ORG` 填充不算）。 */
static void asm86_mark_init(Section *s, uint64_t off) {
    if (!s->has_init) {
        s->has_init = true;
        s->first_init = off;
    }
}

/* 向符号出现序追加一项并复制 name；返回新表项。 */static LangObjSym *asm_sym_order_append(Asm *a, const char *name) {
    if (a->n_sym_order == a->cap_sym_order) {
        size_t ncap = a->cap_sym_order ? a->cap_sym_order * 2 : 8;
        a->sym_order = (LangObjSym *)xrealloc(a->sym_order,
                                              ncap * sizeof *a->sym_order);
        a->cap_sym_order = ncap;
    }
    LangObjSym *rec = &a->sym_order[a->n_sym_order++];
    memset(rec, 0, sizeof *rec);
    rec->name = (char *)xmalloc(strlen(name) + 1);
    strcpy(rec->name, name);
    return rec;
}

/* 定义一个标签。struc 上下文里写 equ 常量（绝对偏移，TC-109 / ADR-0074
 * D8），否则走符号表——`asm_labels` 的三个分支都经这里，免得多处漏改。
 * 返回 false 表示重复定义（诊断已发）。 */
static bool define_label(Asm *a, const char *name, int line, int col) {
    if (a->struc_depth > 0) {
        asm_equ_set(a, name, a->struc[a->struc_depth - 1].off);
        return true;
    }
    int sec = sec_current(a);
    if (!lang_symtab_define(&a->syms, a->file, name, sec, a->org_base,
                            a->secs[sec].size, line, col)) {
        return false;
    }
    LangObjSym *rec = asm_sym_order_append(a, name);
    rec->section = sec;
    rec->offset = a->secs[sec].size;
    rec->global = false;
    rec->section_sym = false;
    /* ASM86 相位布局：记住标签定义时的 PROC/ENDP 序号（ADR-0162 D3）。 */
    asm86_note_label(a, name);
    return true;
}

/* 定义见下方（放在 width_prefix 之后：要复用寄存器表与宽度词表）。
 * 返回 1 = 寄存器名、2 = 尺寸前缀词、0 = 都不是（ADR-0015）。 */
static int label_name_operand_word(const char *name);

/* 寄存器级 CPU 层级检查（regs.dat 第 5 列，ADR-0017）。定义在 cpu_allows
 * 之后，操作数解析（早于它）要用，故在此前置声明。 */
static bool reg_cpu_allows(const Asm *a, const RegDef *r, int line, int col);

/* 定义在本文件后半段（asm_times 附近）；incbin 的 skip/count 也要在布局期
 * 查未决符号，故提前声明。 */
static const char *first_unresolved(const Asm *a, const LangExpr *e);

/* NASM 的伪指令与语句级前缀。单独抽出来给 `{vex}` 用：它后面只允许指令，
 * 不能把这些词当伪指令执行（`{vex} db 1` 必须报错而不是静默吞前缀）。
 * 语句级前缀也在表内：`rep stosb` 里的 `rep` 不能被当成无冒号标签。 */
static bool nasm_directive_or_prefix_word(const char *w) {
    static const char *const dirs[] = {
        "times", "global", "extern", "type", "org", "section", "align", "alignb",
        "sectalign", "bits", "cpu", "db", "dw", "dd", "dq", "dt", "ddq", "do",
        "dy", "dz", "incbin", "resb",
        "resw", "resd", "resq", "rest", "resdq", "reso", "resy", "resz",
        "float", "double", "default", "common", "absolute", "group", "static",
        "struc", "endstruc", "istruc", "iend", "at",
        "rep", "repe", "repz", "repne", "repnz", "lock", "wait", "o16", "o32",
        "a16", "a32", "xacquire", "xrelease", "bnd", NULL
    };
    for (size_t k = 0; dirs[k]; k++) {
        if (strcasecmp(w, dirs[k]) == 0) {
            return true;
        }
    }
    return false;
}

/* NASM 允许省略标签冒号（`名字 指令/伪指令`）。判据反着写：只有**后一个
 * 记号是已知语句头**时，前一个裸标识符才算标签——这样 `mov eax, ebx`
 * 的 `mov` 不会被误当标签。只认语句头，不去枚举「所有非语句头的名字」。 */
static bool nasm_opens_stmt(const LangTok *t) {
    if (!t || t->kind != LANG_TOK_IDENT) {
        return false;
    }
    const char *w = t->text;
    /* 字符串指令走手写编码路径，不在 insns.dat 里（string_lookup 在本文件
     * 后半段才定义，这里按名字判即可）。 */
    static const char *const strs[] = {
        "movsb", "movsw", "movsd", "movsq", "cmpsb", "cmpsw", "cmpsd", "cmpsq",
        "scasb", "scasw", "scasd", "scasq", "lodsb", "lodsw", "lodsd", "lodsq",
        "stosb", "stosw", "stosd", "stosq", "insb", "insw", "insd", "outsb",
        "outsw", "outsd", NULL
    };
    if (nasm_directive_or_prefix_word(w)) {
        return true;
    }
    for (size_t k = 0; strs[k]; k++) {
        if (strcasecmp(w, strs[k]) == 0) {
            return true;
        }
    }
    return insn_db_lookup(w) != NULL;
}

/* NASM 的语句级编码选择前缀：三个连续记号 `{` / 名字 / `}`，大小写不敏感。
 * 它不是操作数装饰器，故只在这里与 `extract_tail_decorator` 的独立组里识别。
 * 返回值是位掩码：1 = `{vex}`（ADR-0143）、2 = `{evex}`、4 = `{nf}`、
 * 8 = `{rex2}`（ADR-0177）；0 表示不是选择前缀（例如掩码 `{k1}`）。
 * ADR-0174 起，`{evex}`/`{nf}` 也走这条通道——APX 整数指令的 EVEX 形式
 * 与同名传统形式同签名，只能靠显式选择区分。 */
static unsigned head_prefix_at(const LangTok *v, size_t n, size_t i) {
    if (i + 2 >= n || !is_punct(&v[i], "{") ||
        v[i + 1].kind != LANG_TOK_IDENT || !is_punct(&v[i + 2], "}")) {
        return 0;
    }
    if (strcasecmp(v[i + 1].text, "vex") == 0) {
        return 1u;
    }
    if (strcasecmp(v[i + 1].text, "evex") == 0) {
        return 2u;
    }
    if (strcasecmp(v[i + 1].text, "nf") == 0) {
        return 4u;
    }
    if (strcasecmp(v[i + 1].text, "rex2") == 0) {
        return 8u;
    }
    return 0;
}

/* 处理语句的标签前缀链，返回首个非标签记号的下标。两趟都会更新
 * 归属基；只有第一趟真正定义符号。失败时 *ok 为 false。 */
static size_t asm_labels(Asm *a, const LangIrStmt *s, bool *ok) {
    const LangTok *v = s->v;
    size_t         n = s->n;
    size_t         i = 0;

    *ok = true;
    for (;;) {
        if (i + 1 < n && v[i].kind == LANG_TOK_IDENT &&
            is_punct(&v[i + 1], ":")) {
            /* name: 或 ..@N.name:（新鲜名按完整名处理） */
            const char *name = v[i].text;
            bool        fresh = strncmp(name, "..@", 3) == 0;
            /* 名字在操作数位置会被优先解释成寄存器或尺寸前缀时，这个
             * 标签定义出来也永远引用不到（ADR-0015）：`ax:` 之后的
             * `jmp ax` 其实是 FF E0；`byte:` 之后的 `jmp byte` 直接报
             * 「尺寸前缀需要内存操作数」。只判顶层裸名——`.name:` 的
             * `.name` 是另一个记号，实测可正常引用，不在此列。 */
            if (!fresh) {
                int bad = label_name_operand_word(name);
                if (bad == 1 && !a->asm86) {
                    diag_error_c_at("AS001", a->file, v[i].line, v[i].col,
                                    "label name '%s' is a register", name);
                    *ok = false;
                    return i;
                }
                if (bad == 2) {
                    diag_error_c_at("AS002", a->file, v[i].line, v[i].col,
                                    "label name '%s' is a size specifier",
                                    name);
                    *ok = false;
                    return i;
                }
            }
            if (a->struc_depth > 0 || a->pass == 1) {
                if (!define_label(a, name, v[i].line, v[i].col)) {
                    *ok = false;
                    return i;
                }
            }
            if (!fresh) {
                set_last_label(a, name);
            }
            i += 2;
        } else if (i + 2 < n && is_punct(&v[i], ".") &&
                   v[i + 1].kind == LANG_TOK_IDENT &&
                   is_punct(&v[i + 2], ":")) {
            /* .name:：局部标签，完整名 <归属基>.name */
            if (!a->last_label) {
                if (!a->nasm) {
                    diag_error_c_at("AS003", a->file, v[i].line, v[i].col,
                                    "local label '.%s' without preceding "
                                    "non-local label",
                                    v[i + 1].text);
                    *ok = false;
                    return i;
                }
                /* NASM 允许孤立的局部标签（文件开头直接 `.start:`，实测
                 * `-f bin` 通过）：它们是某个匿名归属基的成员。这里给一个
                 * 稳定的合成基名，后续 `.name` 引用与定义才对得上。 */
                set_last_label(a, "..@orphan");
            }
            const char *full = local_full_name(a, v[i + 1].text);
            if (a->struc_depth > 0 || a->pass == 1) {
                if (!define_label(a, full, v[i].line, v[i].col)) {
                    *ok = false;
                    return i;
                }
            }
            i += 3; /* full 借用驻留池，不释放 */
        } else if (a->nasm && is_punct(&v[i], ".") && i + 1 < n &&
                   v[i + 1].kind == LANG_TOK_IDENT &&
                   ((i + 2 < n && nasm_opens_stmt(&v[i + 2])) ||
                    i + 2 >= n)) {
            /* 无冒号的局部标签（NASM：`.member resd 1`，TC-109）：完整名
             * `<归属基>.<member>`。`.` 是 PUNCT、后面才是 IDENT，上面
             * 两个分支都接不住。判据与无冒号非局部标签同源：后一个词必须
             * 是语句头，否则不当标签（`[eax] + 4` 一类不会走到这里，但
             * 保守起见仍按同一判据）。 */
            if (!a->last_label) {
                set_last_label(a, "..@orphan");
            }
            const char *full = local_full_name(a, v[i + 1].text);
            if (a->struc_depth > 0 || a->pass == 1) {
                if (!define_label(a, full, v[i].line, v[i].col)) {
                    *ok = false;
                    return i;
                }
            }
            i += 2;
        } else if (a->nasm && v[i].kind == LANG_TOK_IDENT &&
                   !nasm_opens_stmt(&v[i]) &&
                   ((i + 1 < n && v[i + 1].kind == LANG_TOK_IDENT &&
                     strcasecmp(v[i + 1].text, "equ") != 0 &&
                     nasm_opens_stmt(&v[i + 1])) ||
                    i + 1 >= n)) {
            /* NASM 无冒号标签（ADR-0074 D3）：`名字 指令/伪指令` 或独占一行
             * 的裸名。`name equ expr` 归 asm_equ，不走这里。
             * 首个词本身是语句头（指令、伪指令、前缀）时不是标签：
             * `rep stosb` 的两个词都是关键字，少了这一条会把 `rep` 定义成
             * 标签，随后 `.local` 全挂到 `rep` 名下（jcsample 实测）。 */
            const char *name = v[i].text;
            int bad = label_name_operand_word(name);
            if (bad == 1) {
                diag_error_c_at("AS001", a->file, v[i].line, v[i].col,
                                "label name '%s' is a register", name);
                *ok = false;
                return i;
            }
            if (bad == 2) {
                diag_error_c_at("AS002", a->file, v[i].line, v[i].col,
                                "label name '%s' is a size specifier", name);
                *ok = false;
                return i;
            }
            if (a->struc_depth > 0 || a->pass == 1) {
                if (!define_label(a, name, v[i].line, v[i].col)) {
                    *ok = false;
                    return i;
                }
            }
            set_last_label(a, name);
            i += 1;
        } else {
            break;
        }
    }
    return i;
}

/* ================================================================
 * 引号字面量
 * ================================================================ */

static int hex_val(int c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

/* 解码带引号的字面量（text 含首尾引号）。成功时 *bytes 为 malloc 分配的
 * 字节串（长度 0 时为 NULL），*n 为字节数，*quote 为引号字符。
 *
 * 语义见 ADR-0069：单/双引号不处理转义、反引号处理 NASM 全集；唯一实现
 * 在 src/quote.c，本函数只把 QuoteStatus 翻译成本前端的诊断码。 */
static bool decode_quoted(Asm *a, const LangTok *t, unsigned char **bytes,
                          size_t *n, char *quote) {
    const char   *s = t->text;
    size_t        len = strlen(s);
    unsigned char tmp[1024];
    size_t        got = 0;
    QuoteErr      qe = {QUOTE_OK, 0, 0};

    *quote = s[0];
    if (len > sizeof tmp) {
        diag_error_c_at("AS004", a->file, t->line, t->col,
                        "string literal too long");
        return false;
    }
    QuoteStatus st = quote_decode(s, len, tmp, sizeof tmp, &got, &qe);
    switch (st) {
    case QUOTE_OK:
        break;
    case QUOTE_ERR_ESCAPE_EOL:
        diag_error_c_at("AS004", a->file, t->line, t->col,
                        "unterminated escape sequence in string literal");
        return false;
    case QUOTE_ERR_BAD_HEX:
        diag_error_c_at("AS005", a->file, t->line, t->col,
                        "invalid \\x escape in string literal");
        return false;
    case QUOTE_ERR_BAD_UNICODE:
        diag_error_c_at("AS005", a->file, t->line, t->col,
                        "invalid \\u or \\U escape in string literal");
        return false;
    case QUOTE_ERR_UNKNOWN_ESCAPE: {
        char msg[96];
        snprintf(msg, sizeof msg,
                 "unknown escape sequence '\\%c' in string literal", qe.esc);
        diag_error_c_at("AS006", a->file, t->line, t->col, msg);
        return false;
    }
    default:
        diag_error_c_at("AS004", a->file, t->line, t->col,
                        "invalid string literal");
        return false;
    }

    *n = got;
    if (got == 0) {
        *bytes = NULL;
        return true;
    }
    *bytes = (unsigned char *)malloc(got);
    if (!*bytes) {
        diag_oom();
        return false;
    }
    memcpy(*bytes, tmp, got);
    return true;
}

/* 单引号字符常量：1..8 字节，按小端打包为整数（`'ab'` = 0x6261）。
 * 上限与语义与 `%` 前端 expr.c 的 parse_charconst 一致（ADR-0031 D7），
 * 两个前端的字符常量不再各说各话。 */
static bool decode_char_const(Asm *a, const LangTok *t, int64_t *out) {
    unsigned char *bytes = NULL;
    size_t         n = 0;
    char           quote = 0;

    if (!decode_quoted(a, t, &bytes, &n, &quote)) {
        return false;
    }
    /* 字符常量只认单引号与反引号（ADR-0069 D3）；双引号在这里是数据串，
     * 出现在表达式位置就是用法错误。 */
    if (quote != '\'' && quote != '`') {
        free(bytes);
        diag_error_c_at("AS007", a->file, t->line, t->col,
                        "double-quoted strings are only allowed in db; "
                        "use single quotes or backquotes for a character "
                        "constant");
        return false;
    }
    if (n == 0) {
        free(bytes);
        diag_error_c_at("AS008", a->file, t->line, t->col,
                        "empty character constant");
        return false;
    }
    if (n > 8) {
        free(bytes);
        diag_error_c_at("AS009", a->file, t->line, t->col,
                        "character constant too long (max 8 bytes)");
        return false;
    }
    uint64_t v = 0;
    for (size_t i = 0; i < n; i++) {
        v |= (uint64_t)bytes[i] << (8 * i);
    }
    *out = (int64_t)v;
    free(bytes);
    return true;
}

/* ================================================================
 * 汇编期表达式求值（原子只允许数字与符号引用）
 * ================================================================ */

/* 记录一次符号引用（ADR-0028；访问类见 ADR-0065）。只在清单开启时收集；
 * 同一 (名字, 行, 列) 只记一次——分支松弛与两趟求值会重复命中同一处引用。
 * 访问类不进键：一个记号只有一种角色，同位置出现两种类就是缺陷
 * （ADR-0065 D5）。
 *
 * 去重走开放寻址表（ADR-0034 D1）：原先线性扫已收集表，规模一上来就是
 * 二次（10 万条引用 10.7s）。表项存名字指针，名字的副本归 xrefs[]。 */
#define XREF_MIN_SLOTS 256u

static uint64_t xref_hash(const char *name, int line, int col) {
    uint64_t h = 1469598103934665603ULL; /* FNV-1a */
    for (const char *s = name; *s; s++) {
        h ^= (unsigned char)*s;
        h *= 1099511628211ULL;
    }
    h ^= (uint64_t)(uint32_t)line;
    h *= 1099511628211ULL;
    h ^= (uint64_t)(uint32_t)col;
    h *= 1099511628211ULL;
    return h;
}

/* 重建为 ns 个槽（2 的幂）并把现有表项重挂进去。 */
static void xref_slots_grow(Asm *a, size_t ns) {
    XrefSlot *slots = (XrefSlot *)calloc(ns, sizeof *slots);
    if (!slots) {
        diag_oom();
    }
    for (size_t k = 0; k < a->xref_nbuckets; k++) {
        XrefSlot *old = &a->xref_slots[k];
        if (!old->name) {
            continue;
        }
        size_t j = (size_t)(old->hash & (uint64_t)(ns - 1));
        while (slots[j].name) {
            j = (j + 1) & (ns - 1);
        }
        slots[j] = *old;
    }
    free(a->xref_slots);
    a->xref_slots = slots;
    a->xref_nbuckets = ns;
}

static void asm_note_ref(Asm *a, const char *name, int line, int col,
                         RefAccess acc) {
    if (!a->want_list) {
        return;
    }
    if (acc == REF_ACC_NONE) { /* 未分类即缺陷：宁可显式标 A 也不留空 */
        acc = REF_ACC_ADDR;
    }
    if (!a->xref_slots) {
        xref_slots_grow(a, XREF_MIN_SLOTS);
    }
    uint64_t h = xref_hash(name, line, col);
    size_t   mask = a->xref_nbuckets - 1;
    size_t   j = (size_t)(h & (uint64_t)mask);
    while (a->xref_slots[j].name) {
        if (a->xref_slots[j].hash == h && a->xref_slots[j].line == line &&
            a->xref_slots[j].col == col &&
            strcmp(a->xref_slots[j].name, name) == 0) {
            return;
        }
        j = (j + 1) & mask;
    }
    if (a->n_xrefs == a->cap_xrefs) {
        size_t ncap = a->cap_xrefs ? a->cap_xrefs * 2 : 16;
        a->xrefs = (XrefRec *)xrealloc(a->xrefs, ncap * sizeof *a->xrefs);
        a->cap_xrefs = ncap;
    }
    XrefRec *rec = &a->xrefs[a->n_xrefs++];
    rec->name = (char *)xmalloc(strlen(name) + 1);
    strcpy(rec->name, name);
    rec->line = line;
    rec->col = col;
    rec->acc = acc;

    a->xref_slots[j].name = rec->name;
    a->xref_slots[j].hash = h;
    a->xref_slots[j].line = line;
    a->xref_slots[j].col = col;
    if (a->n_xrefs * 10 > a->xref_nbuckets * 7) { /* 装载因子 0.7 */
        xref_slots_grow(a, a->xref_nbuckets * 2);
    }
}

static bool asm_parse_int(const Asm *a, const char *s, int64_t *out) {
    if (a->asm86) {
        return lang_parse_int_asm86(s, out);
    }
    return a->nasm ? lang_parse_int_nasm(s, out) : lang_parse_int(s, out);
}

static bool asm_eval(Asm *a, const LangExpr *e, int64_t *out, RefAccess acc) {
    switch (e->kind) {
    case LANG_EXPR_NUMBER:
        if (!asm_parse_int(a, e->u.text, out)) {
            diag_error_c_at("AS010", a->file, e->line, e->col,
                            "invalid integer literal '%s'", e->u.text);
            return false;
        }
        return true;

    case LANG_EXPR_FLOAT:
        diag_error_c_at("AS011", a->file, e->line, e->col,
                        "floating-point literal is only allowed in float/double "
                        "initializers");
        return false;

    case LANG_EXPR_STRING: {
        /* asm_eval 只持有字面量原文，借用临时记号交给解码器。 */
        LangTok t;
        t.kind = LANG_TOK_STRING;
        t.text = e->u.text;
        t.line = e->line;
        t.col = e->col;
        return decode_char_const(a, &t, out);
    }

    case LANG_EXPR_CURRENT: {
        /* 松弛阶段：`$` 必须按被求值语句自身的位置计算，而非
         * 求值时刻 a->cur 指向的节末尾（见 relax_step）。 */
        if (a->has_cur_override) {
            *out = a->cur_override;
            return true;
        }
        int      sec = sec_current(a);
        uint64_t off =
            (a->pass == 1) ? a->secs[sec].size : a->secs[sec].bytes.len;
        *out = (int64_t)(a->org_base + a->secs[sec].file_off + off);
        return true;
    }

    case LANG_EXPR_SECBASE: {
        /* `$$`（ADR-0073 D2）：与 `$` 共用同一条「org 基址 + 节拼接偏移」
         * 折算，只是不含节内偏移。松弛期的 cur_override 只改「当前位置」，
         * 节基址不随之变化，故这里不看它。 */
        int sec = sec_current(a);
        *out = (int64_t)(a->org_base + a->secs[sec].file_off);
        return true;
    }

    case LANG_EXPR_IDENT: {
        int64_t cv;
        if (asm_equ_find(a, e->u.text, &cv)) {
            *out = cv; /* `equ` 常量是纯数值，不记符号引用也不产生重定位 */
            return true;
        }
        const LangSymbol *sym = lang_symtab_find(&a->syms, e->u.text);
        asm_note_ref(a, e->u.text, e->line, e->col, acc);
        if (!sym) {
            diag_error_c_at("AS012", a->file, e->line, e->col,
                            "undefined symbol '%s'",
                            e->u.text);
            return false;
        }
        *out = (int64_t)(sym->base + a->secs[sym->section].file_off +
                         sym->offset);
        return true;
    }

    case LANG_EXPR_CALL:
        diag_error_c_at("AS013", a->file, e->line, e->col,
                        "function calls are not supported in assembly operands");
        return false;

    case LANG_EXPR_WRT:
        if (!nasm_wrt_check(a, e->u.wrt.special, e->line, e->col)) {
            return false;
        }
        return asm_eval(a, e->u.wrt.expr, out, acc);

    case LANG_EXPR_UNARY: {
        int64_t v;
        if (strcmp(e->u.unary.op, "offset") == 0) {
            /* ASM86 的 `OFFSET sym`（ADR-0162 D2）：符号值已经是段内偏移，
             * 这里只求值、不再折算物理地址。 */
            return asm_eval(a, e->u.unary.operand, out, acc);
        }
        if (!asm_eval(a, e->u.unary.operand, &v, acc)) {
            return false;
        }
        /* ASM86 的 `NOT 常数` 用于 8 位掩码（`NOT 80H` → 7FH）：按常量的
         * 自然字节宽度取反，避免负值把形式选择推到 16 位（ADR-0162 D2）。 */
        if (a->asm86 && strcmp(e->u.unary.op, "~") == 0 && v >= 0 &&
            v <= 0xFF) {
            *out = (int64_t)((~v) & 0xFF);
            return true;
        }
        return lang_eval_unary(e->u.unary.op, v, out);
    }

    case LANG_EXPR_BINARY: {
        const char *op = e->u.binary.op;
        int64_t     l, r;

        if (!asm_eval(a, e->u.binary.lhs, &l, acc)) {
            return false;
        }
        /* 逻辑运算短路求值 */
        if (strcmp(op, "&&") == 0) {
            if (l == 0) {
                *out = 0;
                return true;
            }
            if (!asm_eval(a, e->u.binary.rhs, &r, acc)) {
                return false;
            }
            *out = r != 0 ? 1 : 0;
            return true;
        }
        if (strcmp(op, "||") == 0) {
            if (l != 0) {
                *out = 1;
                return true;
            }
            if (!asm_eval(a, e->u.binary.rhs, &r, acc)) {
                return false;
            }
            *out = r != 0 ? 1 : 0;
            return true;
        }
        if (!asm_eval(a, e->u.binary.rhs, &r, acc)) {
            return false;
        }
        return lang_eval_binary(a->file, e->line, e->col, op, l, r, out);
    }
    }
    diag_error_c_at("AS014", a->file, e->line, e->col, "unsupported expression");
    return false;
}

/* ---------------- 引用感知求值（elf64 重定位产生） ---------------- */

/* 表达式中的一个符号引用：coef 为累计系数，contrib 为 `$` 的位置
 * 偏移（IDENT 恒 0），is_section 标记 `$` 的 SECTION 符号引用。 */
typedef struct {
    const char *name; /* 借用表达式原文（IDENT）；`$` 为 NULL */
    int64_t coef;
    int64_t contrib;
    bool    is_section;
} SymRef;

/* 表达式求值结果：value 为常量部分，refs 为符号引用集合。 */
typedef struct {
    int64_t value;
    SymRef  refs[8];
    int     n_refs;
    const char *wrt; /* ADR-0090：nasm 后缀修饰名（借用表达式原文） */
} SymRefs;

/* 定义见下方 global/extern 声明区。 */
static bool decl_find(const DeclEntry *decls, size_t n, const char *name);

/* 引用感知表达式求值（仅 elf64 使用；eval_write 的底层）。
 * 符号按 0 参与整数运算，由 coef/contrib 记录；合并与重定位决策由
 * eval_write 完成。 */
static bool asm_eval_refs(Asm *a, const LangExpr *e, SymRefs *out,
                          RefAccess acc) {
    memset(out, 0, sizeof *out);
    switch (e->kind) {
    case LANG_EXPR_NUMBER:
        if (!lang_parse_int(e->u.text, &out->value)) {
            diag_error_c_at("AS010", a->file, e->line, e->col,
                            "invalid integer literal '%s'", e->u.text);
            return false;
        }
        return true;

    case LANG_EXPR_FLOAT:
        diag_error_c_at("AS011", a->file, e->line, e->col,
                        "floating-point literal is only allowed in float/double "
                        "initializers");
        return false;

    case LANG_EXPR_STRING: {
        LangTok t;
        t.kind = LANG_TOK_STRING;
        t.text = e->u.text;
        t.line = e->line;
        t.col = e->col;
        return decode_char_const(a, &t, &out->value);
    }

    case LANG_EXPR_CURRENT: {
        int      sec = sec_current(a);
        uint64_t off =
            (a->pass == 1) ? a->secs[sec].size : a->secs[sec].bytes.len;
        out->refs[0].is_section = true;
        out->refs[0].coef = 1;
        out->refs[0].contrib =
            (int64_t)(a->org_base + a->secs[sec].file_off + off);
        out->n_refs = 1;
        return true;
    }

    case LANG_EXPR_SECBASE: {
        int sec = sec_current(a);
        out->refs[0].is_section = true;
        out->refs[0].coef = 1;
        out->refs[0].contrib = (int64_t)(a->org_base + a->secs[sec].file_off);
        out->n_refs = 1;
        return true;
    }

    case LANG_EXPR_IDENT:
        {
            int64_t cv;
            if (asm_equ_find(a, e->u.text, &cv)) {
                out->value = cv; /* 常量：纯数值，不贡献 refs */
                return true;
            }
        }
        /* ADR-0065 D1：obj 格式的符号操作数只走这条路（第二趟 eval_write），
         * 原先这里不记引用，于是清单里只剩分支目标——`-f elf64` 下
         * `mov eax, [msg]` 一类全丢。去重键与 asm_eval 共用，两趟命中同一
         * 位置只留一条。 */
        asm_note_ref(a, e->u.text, e->line, e->col, acc);
        if (!lang_symtab_find(&a->syms, e->u.text) &&
            !decl_find(a->extern_decls, a->n_externs, e->u.text)) {
            diag_error_c_at("AS012", a->file, e->line, e->col,
                            "undefined symbol '%s'",
                            e->u.text);
            return false;
        }
        out->refs[0].name = e->u.text; /* 借用表达式原文 */
        out->refs[0].coef = 1;
        out->n_refs = 1;
        return true;

    case LANG_EXPR_CALL:
        diag_error_c_at("AS013", a->file, e->line, e->col,
                        "function calls are not supported in assembly operands");
        return false;

    case LANG_EXPR_WRT:
        if (!asm_eval_refs(a, e->u.wrt.expr, out, acc)) {
            return false;
        }
        if (out->wrt && strcmp(out->wrt, e->u.wrt.special) != 0) {
            diag_error_c_at("AS256", a->file, e->line, e->col,
                            "conflicting 'wrt' modifiers");
            return false;
        }
        out->wrt = e->u.wrt.special;
        return true;

    case LANG_EXPR_UNARY: {
        if (!asm_eval_refs(a, e->u.unary.operand, out, acc)) {
            return false;
        }
        const char *op = e->u.unary.op;
        if (strcmp(op, "+") == 0) {
            return true;
        }
        if (strcmp(op, "-") == 0) {
            out->value = (int64_t)(0u - (uint64_t)out->value);
            for (int i = 0; i < out->n_refs; i++) {
                out->refs[i].coef = -out->refs[i].coef;
            }
            return true;
        }
        if (out->n_refs > 0) {
            diag_error_c_at("AS015", a->file, e->line, e->col,
                            "symbol reference cannot be used with operator "
                            "'%s'",
                            op);
            return false;
        }
        return lang_eval_unary(op, out->value, &out->value);
    }

    case LANG_EXPR_BINARY: {
        const char *op = e->u.binary.op;
        SymRefs     l, r;

        if (strcmp(op, "&&") == 0 || strcmp(op, "||") == 0) {
            if (!asm_eval_refs(a, e->u.binary.lhs, &l, acc)) {
                return false;
            }
            if (l.n_refs > 0) {
                diag_error_c_at("AS015", a->file, e->line, e->col,
                                "symbol reference cannot be used with operator "
                                "'%s'",
                                op);
                return false;
            }
            bool sc = strcmp(op, "&&") == 0 ? l.value == 0 : l.value != 0;
            if (sc) {
                out->value = strcmp(op, "&&") == 0 ? 0 : 1;
                return true;
            }
            if (!asm_eval_refs(a, e->u.binary.rhs, &r, acc)) {
                return false;
            }
            if (r.n_refs > 0) {
                diag_error_c_at("AS015", a->file, e->line, e->col,
                                "symbol reference cannot be used with operator "
                                "'%s'",
                                op);
                return false;
            }
            out->value = r.value != 0 ? 1 : 0;
            return true;
        }

        if (!asm_eval_refs(a, e->u.binary.lhs, &l, acc)) {
            return false;
        }
        if (!asm_eval_refs(a, e->u.binary.rhs, &r, acc)) {
            return false;
        }
        if (strcmp(op, "+") == 0 || strcmp(op, "-") == 0) {
            int64_t rv = r.value;
            if (strcmp(op, "-") == 0) {
                for (int i = 0; i < r.n_refs; i++) {
                    r.refs[i].coef = -r.refs[i].coef;
                }
                rv = (int64_t)(0u - (uint64_t)rv);
            }
            if (l.n_refs + r.n_refs > 8) {
                diag_error_c_at("AS016", a->file, e->line, e->col,
                                "too many symbol references in expression");
                return false;
            }
            out->value = (int64_t)((uint64_t)l.value + (uint64_t)rv);
            memcpy(out->refs, l.refs, (size_t)l.n_refs * sizeof l.refs[0]);
            memcpy(out->refs + l.n_refs, r.refs,
                   (size_t)r.n_refs * sizeof r.refs[0]);
            out->n_refs = l.n_refs + r.n_refs;
            return true;
        }
        if (l.n_refs > 0 || r.n_refs > 0) {
            diag_error_c_at("AS015", a->file, e->line, e->col,
                            "symbol reference cannot be used with operator "
                            "'%s'",
                            op);
            return false;
        }
        return lang_eval_binary(a->file, e->line, e->col, op, l.value,
                                r.value, &out->value);
    }
    }
    diag_error_c_at("AS014", a->file, e->line, e->col, "unsupported expression");
    return false;
}

/* 合并同名引用（coef 求和），返回独立符号数。合并后 refs[0..*n-1]
 * 为各独立符号的累计 coef。 */
static int refs_merge(SymRefs *r) {
    int n = 0;
    for (int i = 0; i < r->n_refs; i++) {
        SymRef *x = &r->refs[i];
        bool    found = false;
        for (int k = 0; k < n; k++) {
            SymRef *y = &r->refs[k];
            bool    same = x->is_section == y->is_section &&
                        ((x->is_section) ||
                         strcmp(x->name ? x->name : "",
                                y->name ? y->name : "") == 0);
            if (same) {
                y->coef += x->coef;
                y->contrib += x->contrib;
                found = true;
                break;
            }
        }
        if (!found) {
            r->refs[n++] = *x;
        }
    }
    /* 系数消成 0 的项（`sym - sym`、`(a - a)`）不再算引用：否则
     * `[tbl + (m - m)]` 会被当成「两个符号之和」报 AS018。 */
    int m = 0;
    for (int i = 0; i < n; i++) {
        if (r->refs[i].coef != 0) {
            r->refs[m++] = r->refs[i];
        }
    }
    r->n_refs = m;
    return m;
}

/* 符号是否在本文件里声明过 `global`（ADR-0092 D3/D4/D5：`..got`/`..plt`/
 * `..sym` 只接受 extern 或声明为 global 的符号，普通局部拒）。 */
static bool sym_is_global_decl(const Asm *a, const char *name) {
    for (size_t i = 0; i < a->n_globals; i++) {
        if (strcmp(a->global_decls[i].name, name) == 0) {
            return true;
        }
    }
    return false;
}

/* 求值写入表达式（elf64 第二趟）：产出字段常量值与至多一个重定位
 * 目标。*name 指向表达式原文或节名（调用方复制）；*sec_idx == -1 为
 * 普通/外部符号，>= 0 为 SECTION 符号。 */
static bool eval_write(Asm *a, const LangExpr *e, int64_t *field,
                       bool *has_reloc, const char **name, int *sec_idx,
                       RefAccess acc, bool pc_rel, const char **wrt) {
    SymRefs r;
    if (!asm_eval_refs(a, e, &r, acc)) {
        return false;
    }
    int n = refs_merge(&r);
    *field = r.value;
    *has_reloc = false;
    if (wrt) {
        *wrt = NULL;
    }
    if (r.wrt && !nasm_wrt_check(a, r.wrt, e->line, e->col)) {
        return false;
    }
    if (r.wrt && pc_rel && wrt_kind(r.wrt) == WRT_KIND_GOTPC) {
        /* PC 相对上下文（rip-relative 内存、call/jmp，ADR-0090 D3）：NASM
         * 只接受**裸外部符号**——常量偏移报 “invalid access to an external
         * symbol”，本文件定义的符号会让 NASM 自身 panic，两者都不纳入
         * 兼容面。ELF32 则完全没有 PC 相对的 GOT 重定位类型。 */
        if (a->format == LANG_FMT_ELF32) {
            diag_error_c_at("AS256", a->file, e->line, e->col,
                            "'wrt ..gotpc' cannot produce PC-relative GOT "
                            "references in elf32");
            return false;
        }
        const LangSymbol *ls = (n == 1 && !r.refs[0].is_section)
                                   ? lang_symtab_find(&a->syms, r.refs[0].name)
                                   : NULL;
        if (n != 1 || r.refs[0].coef != 1 || r.value != 0 ||
            r.refs[0].is_section || (ls && ls->section >= 0)) {
            diag_error_c_at("AS256", a->file, e->line, e->col,
                            "'wrt ..gotpc' in a PC-relative operand requires "
                            "a plain external symbol");
            return false;
        }
    }
    if (n == 0) {
        /* 纯常量：NASM 接受 `dd 5 wrt ..gotpc` 并忽略修饰（实测），
         * 这里同样按常量写出，不留下拉修饰。 */
        return true;
    }
    if (n > 2) {
        diag_error_c_at("AS016", a->file, e->line, e->col,
                        "too many symbol references in expression");
        return false;
    }
    if (n == 2) {
        int64_t c0 = r.refs[0].coef, c1 = r.refs[1].coef;
        if ((c0 == 1 && c1 == -1) || (c0 == -1 && c1 == 1)) {
            /* 唯一消解语境：同节标签差（含 `$` 与同节标签之差） */
            const LangSymbol *s0 = r.refs[0].is_section
                                       ? NULL
                                       : lang_symtab_find(&a->syms,
                                                          r.refs[0].name);
            const LangSymbol *s1 = r.refs[1].is_section
                                       ? NULL
                                       : lang_symtab_find(&a->syms,
                                                          r.refs[1].name);
            int sec0 = r.refs[0].is_section ? sec_current(a)
                                            : (s0 ? s0->section : -1);
            int sec1 = r.refs[1].is_section ? sec_current(a)
                                            : (s1 ? s1->section : -1);
            if (sec0 < 0 || sec1 < 0 || sec0 != sec1) {
                diag_error_c_at("AS017", a->file, e->line, e->col,
                                "symbol difference requires both symbols to "
                                "be defined in the same section");
                return false;
            }
            *field = 0;
            if (!asm_eval(a, e, field, acc)) { /* 全量解析（同节，必可求值） */
                return false;
            }
            return true;
        }
        diag_error_c_at("AS018", a->file, e->line, e->col,
                        "sum of symbol references is not supported");
        return false;
    }
    /* n == 1 */
    const SymRef *x = &r.refs[0];
    if (x->coef == 0) {
        return true; /* 如 sym - sym：消解为常量 */
    }
    if (x->coef != 1 && x->coef != -1) {
        diag_error_c_at("AS019", a->file, e->line, e->col,
                        "unsupported symbol reference combination");
        return false;
    }
    int wk = r.wrt ? wrt_kind(r.wrt) : WRT_KIND_NONE;
    if (wk == WRT_KIND_GOT || wk == WRT_KIND_PLT || wk == WRT_KIND_SYM) {
        /* ADR-0092 D3–D5：三者都要求符号级重定位，普通局部没有全局符号
         * 条目（NASM 报 “unable to find a suitable global symbol”）。 */
        const LangSymbol *ls = x->is_section
                                   ? NULL
                                   : lang_symtab_find(&a->syms, x->name);
        bool ext  = !x->is_section && (!ls || ls->section < 0) &&
                    decl_find(a->extern_decls, a->n_externs, x->name);
        bool glob = !x->is_section && sym_is_global_decl(a, x->name);
        if (x->coef != 1 || (!ext && !glob)) {
            diag_error_c_at("AS256", a->file, e->line, e->col,
                            "'wrt %s' requires a plain external or global "
                            "symbol", r.wrt);
            return false;
        }
        if (wk != WRT_KIND_SYM && r.value != 0) {
            diag_error_c_at("AS256", a->file, e->line, e->col,
                            "'wrt %s' requires a symbol without a constant "
                            "offset", r.wrt);
            return false;
        }
    }
    *field = r.value + x->coef * x->contrib;
    *has_reloc = true;
    /* NASM 的加数口径（ADR-0074 D3）：引用**本文件定义的局部符号**时，
     * 重定位打到符号所在节的节符号上，字段里写符号的节内偏移。链接结果
     * 完全相同（S_section + offset = S_symbol），但字段字节与 NASM 一致
     * ——tatum 原先字段恒 0、重定位打符号本身，语料里每个绝对引用都会
     * 差 4 字节。全局符号与 extern 仍打符号本身：链接期可被插入/替换。 */
    /* 判据不是「局部还是全局」，而是「本文件里有没有定义」：NASM 的 ELF
     * 后端按**段**发重定位（outelf.c: elf_add_reloc 只认 segment），符号
     * 只要在本文件里定义过就落到节符号 + 节内偏移，只有 extern 才打符号
     * 本身。用 global 声明当判据会让 `global tbl` 的引用差 4 字节
     * （jchuff-sse2 的 `_jpeg_nbits_table` 实测）。 */
    if (a->nasm && !pc_rel && x->coef == 1 && !x->is_section &&
        wk != WRT_KIND_GOT && wk != WRT_KIND_PLT && wk != WRT_KIND_SYM) {
        const LangSymbol *ls = lang_symtab_find(&a->syms, x->name);
        if (ls && ls->section >= 0) {
            *field = r.value + (int64_t)ls->offset;
            *name = a->secs[ls->section].name;
            *sec_idx = ls->section;
            if (wrt) {
                *wrt = r.wrt;
            }
            return true;
        }
    }
    *name = x->is_section ? a->secs[sec_current(a)].name : x->name;
    *sec_idx = x->is_section ? sec_current(a) : -1;
    if (wrt) {
        *wrt = r.wrt;
    }
    return true;
}

/* 数据宽度 -> 绝对重定位类型（db/dw/dd/dq）。 */
static uint32_t reloc_type_for_width(int w) {
    switch (w) {
    case 1:
        return LANG_R_X86_64_8;
    case 2:
        return LANG_R_X86_64_16;
    case 4:
        return LANG_R_X86_64_32;
    default:
        return LANG_R_X86_64_64;
    }
}

/* 该格式是否支持这种内部重定位类型（ADR-0045 D4 / ADR-0047 D5）。
 *
 * 这里是**唯一关口**：所有重定位都经 reloc_add，格式不支持的类型必须
 * 在发射期就报错——放到 writer 里报会丢掉源码位置，而放到各发射点自查
 * 则是「新增发射点必漏」的老问题（ADR-0041 同一教训）。
 * 返回 false 时已报错。 */
static bool reloc_type_supported(Asm *a, uint32_t type, int line, int col) {
    bool narrow = type == LANG_R_X86_64_8 || type == LANG_R_X86_64_16;
    int  wbits = type == LANG_R_X86_64_8 ? 8 : 16;

    /* `wrt ..gotpc` 的两种类型只有 ELF 有（ADR-0090 D4）。ELF64 两种都认，
     * ELF32 只认 GOTPC32（映射成 R_386_GOTPC）；PC 相对的 GOTPCREL 在
     * eval_write 里已按格式拒收，这里的兜底只为守住唯一关口。 */
    if (type == LANG_R_X86_64_GOTPC32 || type == LANG_R_X86_64_GOTPCREL) {
        if (a->format == LANG_FMT_ELF64) {
            return true;
        }
        if (a->format == LANG_FMT_ELF32 && type == LANG_R_X86_64_GOTPC32) {
            return true;
        }
        diag_error_c_at("AS256", a->file, line, col,
                        "'wrt ..gotpc' is only available in elf32/elf64");
        return false;
    }

    if (type == LANG_R_X86_64_GOT32 || type == LANG_R_X86_64_GOT64 ||
        type == LANG_R_X86_64_GOTOFF64 || type == LANG_R_ELF32_PLT32 ||
        type == LANG_R_ELF32_GOTOFF) {
        /* `wrt ..got`/`..plt`/`..gotoff` 的新增类型（ADR-0092 D7）。格式
         * 白名单在这里兜底；具体上下文与宽度已由 wrt_field 裁决。 */
        bool ok = (a->format == LANG_FMT_ELF64 &&
                   type != LANG_R_ELF32_PLT32 &&
                   type != LANG_R_ELF32_GOTOFF) ||
                  (a->format == LANG_FMT_ELF32 &&
                   type != LANG_R_X86_64_GOT64 &&
                   type != LANG_R_X86_64_GOTOFF64);
        if (ok) {
            return true;
        }
        diag_error_c_at("AS256", a->file, line, col,
                        "this 'wrt' relocation is only available in %s",
                        (type == LANG_R_X86_64_GOT64 ||
                         type == LANG_R_X86_64_GOTOFF64) ? "elf64"
                                                         : "elf32");
        return false;
    }

    if (a->format == LANG_FMT_WIN64 && narrow) {
        /* COFF AMD64 只有 32/64 位重定位 */
        diag_error_c_at("AS020", a->file, line, col,
                        "COFF (win64) has no %d-bit relocation; widen "
                        "the field or use -f elf64",
                        wbits);
        return false;
    }
    if (a->format == LANG_FMT_WIN32 && narrow) {
        /* COFF i386 同样只有 32 位重定位（ADR-0048 D5） */
        diag_error_c_at("AS020", a->file, line, col,
                        "COFF (win32) has no %d-bit relocation; widen "
                        "the field or use -f elf32",
                        wbits);
        return false;
    }
    if (a->format == LANG_FMT_MACHO64) {
        if (narrow) {
            diag_error_c_at("AS020", a->file, line, col,
                            "Mach-O (macho64) has no %d-bit relocation; widen "
                            "the field or use -f elf64",
                            wbits);
            return false;
        }
        if (type == LANG_R_X86_64_32 || type == LANG_R_X86_64_32S) {
            /* ld64 拒绝 32 位绝对地址（64 位镜像里不可链接） */
            diag_error_c_at("AS021", a->file, line, col,
                            "Mach-O (macho64) has no 32-bit absolute "
                            "relocation; use a 64-bit absolute or "
                            "RIP-relative form");
            return false;
        }
    }
    if (lang_fmt_is_obj32(a->format)) {
        /* 32 位格式一整套重定位里没有 64 位类型：`dq sym` 无法表达
         * （NASM 只发一条 32 位重定位并警告零扩展，本实现拒收，
         * ADR-0048 D4）。 */
        if (type == LANG_R_X86_64_64) {
            diag_error_c_at("AS022", a->file, line, col,
                            "%s has no 64-bit relocation; use 'dd' or a "
                            "64-bit output format",
                            lang_fmt_name(a->format));
            return false;
        }
    }
    return true;
}

/* 记录重定位（仅对象格式第二趟）。offset 为字段在节内的起始偏移。
 * line/col 只用于「该格式不支持此类型」的诊断。 */
static bool reloc_add(Asm *a, int sec, uint32_t off, uint32_t type,
                      const char *name, int sec_idx, int64_t addend,
                      int line, int col) {
    if (!reloc_type_supported(a, type, line, col)) {
        return false;
    }
    Section *s = &a->secs[sec];
    if (s->n_relocs == s->cap_relocs) {
        size_t ncap = s->cap_relocs ? s->cap_relocs * 2 : 8;
        s->relocs = (AsmReloc *)xrealloc(s->relocs, ncap * sizeof *s->relocs);
        s->cap_relocs = ncap;
    }
    AsmReloc *r = &s->relocs[s->n_relocs++];
    r->offset = off;
    r->type = type;
    r->addend = addend;
    r->name = (char *)xmalloc(strlen(name) + 1);
    strcpy(r->name, name);
    r->sec_idx = sec_idx;
    return true;
}

/* 判断表达式是否引用符号：引用时第一趟无法求值，只能按最宽形式估计。
 * `equ` 常量是纯数值（ADR-0074 D3），不算符号——否则 `dq SIZE` 一类会
 * 被当成待重定位的量，产出与 NASM 不同的字节。 */
static bool expr_has_symbol(const Asm *a, const LangExpr *e) {
    switch (e->kind) {
    case LANG_EXPR_IDENT: {
        int64_t cv;
        return !asm_equ_find(a, e->u.text, &cv);
    }
    case LANG_EXPR_CURRENT:
    case LANG_EXPR_SECBASE:
    case LANG_EXPR_CALL:
        return true;
    case LANG_EXPR_WRT:
        /* 修饰不影响「是否引用符号」（ADR-0090）：第一趟仍要按最宽形式
         * 估长度，漏掉这一支会让 `mov eax,[sym wrt ..gotpc]` 两趟不等长。 */
        return expr_has_symbol(a, e->u.wrt.expr);
    case LANG_EXPR_UNARY:
        return expr_has_symbol(a, e->u.unary.operand);
    case LANG_EXPR_BINARY:
        return expr_has_symbol(a, e->u.binary.lhs) ||
               expr_has_symbol(a, e->u.binary.rhs);
    default:
        return false;
    }
}

/* 值域判断：signed_only 为真时要求可表示为有符号 bits 位。 */
static bool value_fits(int64_t v, int bits, bool signed_only) {
    if (bits >= 64) {
        return true;
    }
    int64_t lim = (int64_t)1 << (bits - 1);
    if (v < -lim) {
        return false;
    }
    if (v < 0) {
        return true;
    }
    if (signed_only) {
        return v < lim;
    }
    uint64_t hi = (1ULL << bits) - 1;
    return (uint64_t)v <= hi;
}

/* 位移字段（disp16）是按**位宽**解释的无符号量：`0xE876` 与 `-0x178A`
   是同一串字节 `76 E8`，两种写法都该接受。只用于「整个字段被原样写入」
   的位置；disp8 与立即数仍走 value_fits(..., true) —— 它们要么按符号
   扩展、要么靠值域决定编码宽度，语义不同。（BUG-016 / TC-011） */
static bool disp_fits(int64_t v, int bits) {
    return value_fits(v, bits, true) || value_fits(v, bits, false);
}

/* imm8 符号扩展可达（ADR-0025 D2）。`6A`/`83`/`6B` 的 imm8 会被**符号
   扩展**到操作数宽度，所以按补码写的立即数（`0xFFFF` = -1、`0xFF80`
   = -128）同样放得进那个字节——`value_fits(v, 8, true)` 只认 -128..127，
   会把它们判成不可用。判据是两条同时成立：
     ① `disp_fits(v, wb * 8)`：原值必须落在目标宽度内。这条保证超宽
        立即数仍然报错（`push 0x10000` 在 bits 16），不给 NASM 那种
        静默截断留口子。
     ② 截断到 `wb` 字节后的值与「低 8 位符号扩展」相等。
   `wb = width`（上限 8 字节）：符号扩展的目标就是**操作数宽度**。
   长模式的 `and rax, 0xFFFFFFFF` 因此判为不可用（`83 E0 FF` 是与 -1
   做与、不是与 0x00000000FFFFFFFF，产物语义与源码不同）；而 `-1`
   这类按补码写的负数仍放得进 imm8。width 单位为**字节**；为 0
   （未推导出操作数宽度，如纯立即数形式）时退回严格 8 位判据。 */
static bool imm8_ext_fits(int64_t v, int width) {
    if (width <= 0) {
        return value_fits(v, 8, true);
    }
    int      wb = width > 8 ? 8 : width;
    uint64_t mask = (wb >= 8) ? ~(uint64_t)0 : ((1ULL << (wb * 8)) - 1);
    if (wb < 8 && !disp_fits(v, wb * 8)) {
        return false;
    }
    uint64_t t = (uint64_t)v & mask;
    int64_t  ext = (int64_t)(((t & 0xFF) ^ 0x80) - 0x80);
    return t == ((uint64_t)ext & mask);
}

/* imm8/iz 类立即数的目标操作数宽度（字节）。优先用匹配阶段推导出的
   操作数宽度；没有寄存器或内存操作数可供推导时（`push imm` 的
   `68`/`6A` 只有立即数一个操作数）取模式默认：bits 16 → 2 字节、
   bits 32/64 → 4 字节（长模式的 `68` 是 imm32，ADR-0025 D3）。 */
static int imm_target_width(const Asm *a, int gw) {
    if (gw > 0) {
        return gw;
    }
    return a->bits == 16 ? 2 : 4;
}

/* 第一趟遇到符号引用时以 0 占位，第二趟才真正求值。 */
static bool eval_maybe_symbol(Asm *a, const LangExpr *e, int64_t *out,
                              RefAccess acc) {
    if (a->pass == 1 && e && expr_has_symbol(a, e)) {
        *out = 0;
        return true;
    }
    if (!e) {
        *out = 0;
        return true;
    }
    return asm_eval(a, e, out, acc);
}

/* 第二趟做值域检查；第一趟只确定编码长度。
 *
 * 越界策略分两档（ADR-0068 D2/D3）：这里是 **A 族**（字段宽度固定、
 * 截断即语义）。warn 档报 AS241 并返回 true——字节由调用点按写死的
 * 字段宽度截断（`put_le`/`put8` 只取低位），写出的确实是同一个数的
 * 低位；默认档仍报 AS023 拒收。**B 族**（值域参与形式选择）不经过
 * 这里，恒为错误。 */
static bool check_value(Asm *a, int64_t v, int bits, bool signed_only,
                        int line, int col, const char *what) {
    if (a->pass != 2) {
        return true;
    }
    if (!value_fits(v, bits, signed_only)) {
        if (a->number_overflow) {
            diag_warn_c_at("AS241", a->file, line, col,
                           "value %" PRId64 " out of range for %s, truncated "
                           "to %d bits",
                           v, what, bits);
            return true;
        }
        diag_error_c_at("AS023", a->file, line, col,
                        "value %" PRId64 " out of range for %s", v, what);
        return false;
    }
    return true;
}

/* ================================================================
 * 操作数切分
 * ================================================================ */

typedef struct {
    size_t start;
    size_t len;
} Slice;

/* 把 [start, n) 按顶层逗号切分；空切片报错。成功时 *out 为 malloc
 * 分配的切片数组（调用方负责 free），*out_n 为切片数。 */
static bool split_operands(Asm *a, const LangTok *v, size_t n, size_t start,
                           int line, int col, Slice **out, size_t *out_n) {
    Slice *slices = NULL;
    size_t count = 0, cap = 0;
    size_t piece = start;
    int    depth = 0;

    for (size_t j = start; j <= n; j++) {
        bool at_end = j == n;
        bool split = false;
        if (!at_end) {
            if (is_punct(&v[j], "(") || is_punct(&v[j], "[") ||
                is_punct(&v[j], "{")) {
                depth++;
            } else if (is_punct(&v[j], ")") || is_punct(&v[j], "]") ||
                       is_punct(&v[j], "}")) {
                if (depth > 0) {
                    depth--;
                }
            } else if (depth == 0 && is_punct(&v[j], ",")) {
                split = true;
            }
        }
        if (at_end || split) {
            if (j == piece) {
                diag_error_c_at("AS024", a->file, line, col, "empty operand");
                free(slices);
                return false;
            }
            if (count == cap) {
                size_t ncap = cap ? cap * 2 : 8;
                slices = (Slice *)xrealloc(slices, ncap * sizeof *slices);
                cap = ncap;
            }
            slices[count].start = piece;
            slices[count].len = j - piece;
            count++;
            piece = j + 1;
        }
    }
    *out = slices;
    *out_n = count;
    return true;
}

/* 把操作数记号切片中的 `.name` 引用（PUNCT "." + IDENT）合并为完整名
 * 的标识符记号；其余记号原样复制。返回的数组由调用方用
 * lang_toklist_free 释放。 */
/* 把操作数记号里的 `.name` 局部引用合并成 `主标.name`。
 *
 * 文本借用驻留池（ADR-0037）后这里只剩**指针复制**：没有局部引用时
 * 直接返回原切片（*owned = false，零分配），有时才为合并名驻留一次。 */
static bool merge_local_refs(Asm *a, const LangTok *v, size_t n,
                             const LangTok **out, size_t *out_n, bool *owned) {
    bool has_local = false;

    for (size_t i = 0; i + 1 < n; i++) {
        if (is_punct(&v[i], ".") && v[i + 1].kind == LANG_TOK_IDENT) {
            has_local = true;
            break;
        }
    }
    if (!has_local) {
        *out = v;
        *out_n = n;
        *owned = false;
        return true;
    }

    LangTok *nv = (LangTok *)xmalloc((n ? n : 1) * sizeof *nv);
    size_t   m = 0;

    for (size_t i = 0; i < n; i++) {
        if (is_punct(&v[i], ".") && i + 1 < n &&
            v[i + 1].kind == LANG_TOK_IDENT) {
            if (!a->last_label) {
                diag_error_c_at("AS025", a->file, v[i].line, v[i].col,
                                "local label reference '.%s' without preceding "
                                "non-local label",
                                v[i + 1].text);
                free(nv);
                return false;
            }
            nv[m].kind = LANG_TOK_IDENT;
            nv[m].text = local_full_name(a, v[i + 1].text);
            nv[m].line = v[i].line;
            nv[m].col = v[i].col;
            m++;
            i++;
        } else {
            nv[m] = v[i]; /* 文本与位置全部照抄（借用同一驻留串） */
            m++;
        }
    }
    *out = nv;
    *out_n = m;
    *owned = true;
    return true;
}

/* ================================================================
 * 寄存器表
 * ================================================================ */

/* 通用与向量寄存器表（RegDef/REGS[]）由 tools/regs.dat 经
 * tools/gen_cpu_tables.py 生成于 lang_cpu_tables.h；新增寄存器只需
 * 修改数据文件，C 源码无需改动。 */

/* x87 栈寄存器 st / st(i)。width 0 表示非通用宽度，仅由 x87 编码
 * 逻辑解释。不经 reg_lookup 查找，避免被当作地址寄存器或普通操作数。 */
static const RegDef ST_REGS[8] = {
    {"st(0)", 0, 0, false, false}, {"st(1)", 1, 0, false, false},
    {"st(2)", 2, 0, false, false}, {"st(3)", 3, 0, false, false},
    {"st(4)", 4, 0, false, false}, {"st(5)", 5, 0, false, false},
    {"st(6)", 6, 0, false, false}, {"st(7)", 7, 0, false, false},
};

/* 寄存器名比较：ASCII 大小写折叠（ADR-0029 D2）。二分要求严格弱序，
 * 而 strcasecmp 的折叠跟随 locale，不能作为排序依据；regs.dat 的名字
 * 由生成器校验为小写字母数字，生成的 REG_NAME_ORDER 按同一序排列。 */
static int reg_name_cmp(const char *a, const char *b) {
    for (;;) {
        unsigned char ca = (unsigned char)*a++;
        unsigned char cb = (unsigned char)*b++;
        ca = (unsigned char)(ca >= 'A' && ca <= 'Z' ? ca - 'A' + 'a' : ca);
        cb = (unsigned char)(cb >= 'A' && cb <= 'Z' ? cb - 'A' + 'a' : cb);
        if (ca != cb) {
            return ca < cb ? -1 : 1;
        }
        if (!ca) {
            return 0;
        }
    }
}

/* 在 REG_NAME_ORDER 上二分查找（ADR-0029 D1）：REGS[] 保持声明序供
 * 读者按 regs.dat 对照，名字查找不扫描它。 */
static const RegDef *reg_lookup(const char *name) {
    size_t lo = 0;
    size_t hi = sizeof REG_NAME_ORDER / sizeof REG_NAME_ORDER[0];
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        const RegDef *r = &REGS[REG_NAME_ORDER[mid]];
        int c = reg_name_cmp(r->name, name);
        if (c == 0) {
            return r;
        }
        if (c < 0) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return NULL;
}

/* 通用寄存器：宽度 1/2/4/8。xmm（16）、ymm（32）与 st（0）不是地址寄存器。
 * 段寄存器（es/cs/ss/ds）宽度同为 2，但编码域独立，必须按 sreg 标志排除。 */
static bool reg_is_gpr(const RegDef *r) {
    return r && r->width >= 1 && r->width <= 8 && !r->sreg;
}

/* 地址寄存器宽度上限：16 位模式用 16 位基址/变址，64 位模式用 64 位。 */
static int addr_reg_width(const Asm *a) {
    return a->bits == 16 ? 2 : 8;
}

/* ================================================================
 * 操作数模型与解析
 * ================================================================ */

typedef enum { OP_REG, OP_MEM, OP_IMM, OP_ST, OP_FARPTR } OpKind;

typedef struct {
    OpKind        kind;
    int           width;   /* 显式宽度前缀（字节），0 表示未给 */
    int           decl_w;  /* NASM 方言：byte/word/dword/qword 声明的**立即数**
                            * 宽度（非 strict，只约束形式选择、不禁止优化，
                            * `add eax, dword 1` 仍落 83 C0 01）。ADR-0074 D3 */
    bool          strict;  /* strict <width>：强制指定编码宽度 */
    bool          far;     /* `far` 操作数修饰符（仅内存操作数与远指针） */
    int           br_dist; /* NASM 方言的分支距离修饰：0=未给、1=short（强制
                            * rel8）、2=near（强制 rel16/32，不参与松弛）。
                            * 只对直接分支的操作数有意义，ADR-0074 D3 */
    const RegDef *seg;     /* 段超越前缀（es/cs/ss/ds）；NULL 表示未写 */
    int           mask;    /* {k1}..{k7} 装饰符；0 表示无 */
    bool          zeroing; /* {z} 零合并装饰符 */
    int           bcst;    /* {1toN} 广播装饰符；0 表示无 */
    int           rc;      /* {rn-sae}..{rz-sae}/{sae}：1..4=RC 值，
                            * 5=sae；0 表示无 */
    const RegDef *reg;     /* OP_REG */
    int           st;      /* OP_ST：x87 栈寄存器下标 0..7 */
    bool          rip_rel; /* [rel ...] */
    bool          addr_force32; /* NASM 方言：括号内写 `dword` 强制 disp32
                                 * （`lea rdi, [dword rdi - 2]`）。ADR-0074 D8 */
    bool          vsib;    /* OP_MEM：变址是向量寄存器（VSIB，gather/scatter） */
    const RegDef *base;
    const RegDef *index;
    int           scale;
    LangExpr     *disp;    /* OP_MEM 位移表达式，拥有所有权 */
    bool          disp_has_symbol;
    LangExpr     *imm;     /* OP_IMM，拥有所有权 */
    LangExpr     *fp_seg;  /* OP_FARPTR：段选择子表达式，拥有所有权 */
    LangExpr     *fp_off;  /* OP_FARPTR：偏移表达式，拥有所有权 */
    int           line, col;
} Operand;

/* 一条指令的操作数列表；最多四个（vinsertf128/vextractf128 等 AVX
 * 形式需要“目标、源、源、imm8”）。 */
typedef struct OperandList {
    Operand ops[4];
    int     n;
} OperandList;

/* 某个操作数的访问类（ADR-0065 D4）：按指针差取序号，再解 3 位一档
 * 的 `acc`。不在当前指令的操作数表里（分支目标、数据初值等）返回 `A`；
 * `acc` 为 0（该位置不是内存）也返回 `A`——立即数引用本来就是取地址。 */
static RefAccess op_access(const Asm *a, const Operand *op) {
    if (!a->cur_ol) {
        return REF_ACC_ADDR;
    }
    size_t idx = (size_t)(op - a->cur_ol->ops);
    if (idx >= (size_t)a->cur_ol->n) {
        return REF_ACC_ADDR;
    }
    unsigned v = (unsigned)((a->cur_acc >> (3 * idx)) & 7u);
    return v ? (RefAccess)v : REF_ACC_ADDR;
}

static void operand_free(Operand *op) {
    if (op->disp) {
        lang_expr_free(op->disp);
        op->disp = NULL;
    }
    if (op->imm) {
        lang_expr_free(op->imm);
        op->imm = NULL;
    }
    if (op->fp_seg) {
        lang_expr_free(op->fp_seg);
        op->fp_seg = NULL;
    }
    if (op->fp_off) {
        lang_expr_free(op->fp_off);
        op->fp_off = NULL;
    }
}

static int width_prefix(const char *s) {
    if (strcasecmp(s, "byte") == 0) {
        return 1;
    }
    if (strcasecmp(s, "word") == 0) {
        return 2;
    }
    if (strcasecmp(s, "dword") == 0) {
        return 4;
    }
    if (strcasecmp(s, "qword") == 0) {
        return 8;
    }
    if (strcasecmp(s, "tword") == 0) {
        return 10;
    }
    return 0;
}

/* x87 栈寄存器名 → 栈下标 0..7；不是 x87 名字时返回 -1。
 * `st` 与 `st(0)` 等价（索引由调用方从括号里读），`st0`..`st7` 是
 * NASM/反汇编文本的写法（ADR-0031 D4）。比较按 ASCII 大小写折叠，
 * 与寄存器表一致。 */
static int x87_name_index(const char *name) {
    if ((name[0] | 0x20) != 's' || (name[1] | 0x20) != 't') {
        return -1;
    }
    if (name[2] == '\0') {
        return 0;
    }
    if (name[3] == '\0' && name[2] >= '0' && name[2] <= '7') {
        return name[2] - '0';
    }
    return -1;
}

/* ADR-0015：这个名字能不能当标签，取决于它在**操作数位置**会不会被
 * 优先解释成别的东西。只认三个来源，不维护第二张保留字清单：
 *   - 寄存器表命中（GPR、向量寄存器、mm/k、段寄存器 es/cs/ss/ds）；
 *   - 宽度词表命中（byte/word/dword/qword/tword）；
 *   - x87 栈寄存器名 st / st(N) / st0..st7（`st(0)` 语法会先吃掉它，
 *     但未登记在 regs.dat）。
 * 助记符、伪指令、far/near/short、rep 族与 lock 只占语句位置，实测
 * 定义成标签后都能被 jmp 正常引用，因此不在拒绝之列。
 * 返回 1 = 寄存器名、2 = 尺寸前缀词、0 = 都不是。 */
static int label_name_operand_word(const char *name) {
    if (x87_name_index(name) >= 0) {
        return 1;
    }
    if (reg_lookup(name) != NULL) {
        return 1;
    }
    if (width_prefix(name) != 0) {
        return 2;
    }
    return 0;
}

static bool slice_single_reg(const LangTok *v, size_t n, const RegDef **out) {
    if (n == 1 && v[0].kind == LANG_TOK_IDENT) {
        const RegDef *r = reg_lookup(v[0].text);
        if (reg_is_gpr(r)) {
            if (out) {
                *out = r;
            }
            return true;
        }
    }
    return false;
}

static bool slice_has_reg(const LangTok *v, size_t n) {
    for (size_t i = 0; i < n; i++) {
        const RegDef *r = v[i].kind == LANG_TOK_IDENT
                              ? reg_lookup(v[i].text)
                              : NULL;
        /* 段寄存器也要识别为寄存器：否则 `[es]` 会被当成符号表达式，
         * 报「undefined symbol」而不是「地址寄存器非法」。 */
        if (reg_is_gpr(r) || (r && r->sreg)) {
            return true;
        }
    }
    return false;
}

/* 去掉包住整段的最外层括号：`(eax)`、`((edx))` 与 `eax`、`edx` 同义。
 * NASM 里括号只是分组，地址项里的括号会被求值器直接消掉（ADR-0074 D3）。
 * 只剥「配对且吃掉整个区间」的层，`(a + b) * 2` 这种不动。 */
static void strip_outer_parens(const LangTok **pv, size_t *pn) {
    const LangTok *v = *pv;
    size_t         n = *pn;

    while (n >= 3 && is_punct(&v[0], "(")) {
        size_t close = n;
        int    d = 0;
        for (size_t k = 0; k < n; k++) {
            if (is_punct(&v[k], "(")) {
                d++;
            } else if (is_punct(&v[k], ")")) {
                d--;
                if (d == 0) {
                    close = k;
                    break;
                }
            }
        }
        if (close != n - 1) {
            break;
        }
        v++;
        n -= 2;
    }
    *pv = v;
    *pn = n;
}

/* 变址候选：GPR 或向量寄存器。VSIB（gather/scatter）的变址是向量
 * 寄存器；基址仍只允许 GPR。 */
static bool slice_index_reg(const LangTok *v, size_t n, const RegDef **out) {
    strip_outer_parens(&v, &n);
    if (n == 1 && v[0].kind == LANG_TOK_IDENT) {
        const RegDef *r = reg_lookup(v[0].text);
        if (r && (reg_is_gpr(r) || r->sreg || r->width == 16 ||
                  r->width == 32 || r->width == 64)) {
            if (out) {
                *out = r;
            }
            return true;
        }
    }
    return false;
}

/* NASM 允许把地址寄存器括起来写：`[(eax) + 8]` 与 `[eax + 8]` 同义
 * （NASM 的表达式解析里括号只是分组，寄存器项照样落到 RExpression）。
 * 只认「( 单个 GPR )」这一种，别的一律留给常量表达式路径。ADR-0074 D3 */
static bool nasm_paren_reg(const LangTok *v, size_t n, const RegDef **out) {
    if (n == 3 && is_punct(&v[0], "(") && is_punct(&v[2], ")") &&
        v[1].kind == LANG_TOK_IDENT) {
        const RegDef *r = reg_lookup(v[1].text);
        if (r && (reg_is_gpr(r) || r->width == 16 || r->width == 32 ||
                  r->width == 64)) {
            if (out) {
                *out = r;
            }
            return true;
        }
    }
    return false;
}

typedef struct {
    size_t start;
    size_t len;
    int    sign;
} Term;

static bool eval_scale(Asm *a, const LangTok *v, size_t n, int *scale) {
    LangExpr *e = NULL;
    if (!asm_parse_expr(a, v, n, &e)) {
        return false;
    }
    if (expr_has_symbol(a, e)) {
        diag_error_c_at("AS026", a->file, v[0].line, v[0].col,
                        "address scale must be a constant");
        lang_expr_free(e);
        return false;
    }
    int64_t val;
    bool    ok = asm_eval(a, e, &val, REF_ACC_ADDR);
    lang_expr_free(e);
    if (!ok) {
        return false;
    }
    /* 1/2/4/8 是 SIB 的直接比例；3/5/9 靠 `[reg + reg*(s-1)]` 改写表达
     * （ADR-0032 D2，只有在没有基址时才成立），6/7 无法表达。 */
    if (val != 1 && val != 2 && val != 3 && val != 4 && val != 5 &&
        val != 8 && val != 9) {
        diag_error_c_at("AS027", a->file, v[0].line, v[0].col,
                        "address scale must be 1, 2, 3, 4, 5, 8 or 9");
        return false;
    }
    *scale = (int)val;
    return true;
}

static void push_punct(LangTok *v, size_t *n, const char *text, int line,
                       int col) {
    v[*n].kind = LANG_TOK_PUNCT;
    v[*n].text = (char *)text;
    v[*n].line = line;
    v[*n].col = col;
    (*n)++;
}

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
    LangTok  *v;
    size_t    n;
    size_t    cap;
    LangPool *pool;
    bool      ovf; /* 目标缓冲不够（估计不足）：整体放弃展开，交回旧路径 */
} FlatBuf;

typedef struct {
    size_t start;
    size_t len;
    int    sign;
} FlatTerm;

static void fb_push_punct(FlatBuf *b, const char *text, int line, int col) {
    if (b->n >= b->cap) {
        b->ovf = true;
        return;
    }
    LangTok t = {LANG_TOK_PUNCT, text, line, col};
    b->v[b->n++] = t;
}

static void fb_push_number(FlatBuf *b, int64_t val, int line, int col) {
    if (b->n >= b->cap) {
        b->ovf = true;
        return;
    }
    char buf[32];
    int  k = snprintf(buf, sizeof buf, "%" PRId64, val);
    LangTok t = {LANG_TOK_NUMBER,
                 lang_pool_intern(b->pool, buf, (size_t)k), line, col};
    b->v[b->n++] = t;
}

/* 一段记号在顶层（相对深度 0）是否含 + 或 -。 */
static bool flat_has_top_add(const LangTok *v, size_t n) {
    int d = 0;
    for (size_t k = 0; k < n; k++) {
        if (is_punct(&v[k], "(") || is_punct(&v[k], "[")) {
            d++;
        } else if (is_punct(&v[k], ")") || is_punct(&v[k], "]")) {
            if (d > 0) {
                d--;
            }
        } else if (d == 0 &&
                   (is_punct(&v[k], "+") || is_punct(&v[k], "-")) && k > 0) {
            return true;
        }
    }
    return false;
}

/* 按顶层 + / - 切项（与 parse_mem 的项切片同口径，只是不含 `*`）。 */
static size_t flat_split_add(const LangTok *v, size_t n, FlatTerm *out,
                             size_t cap) {
    size_t nt = 0, ts = 0;
    int    sign = 1, d = 0;

    for (size_t k = 0; k < n; k++) {
        if (is_punct(&v[k], "(") || is_punct(&v[k], "[")) {
            d++;
        } else if (is_punct(&v[k], ")") || is_punct(&v[k], "]")) {
            if (d > 0) {
                d--;
            }
        } else if (d == 0 && k > ts &&
                   (is_punct(&v[k], "+") || is_punct(&v[k], "-"))) {
            if (nt < cap) {
                out[nt].start = ts;
                out[nt].len = k - ts;
                out[nt].sign = sign;
                nt++;
            }
            sign = is_punct(&v[k], "-") ? -1 : 1;
            ts = k + 1;
        }
    }
    if (ts < n && nt < cap) {
        out[nt].start = ts;
        out[nt].len = n - ts;
        out[nt].sign = sign;
        nt++;
    }
    return nt;
}

/* 按顶层 * 切因子（符号不管，乘以常数的分配只关心因子集合）。 */
static size_t flat_split_mul(const LangTok *v, size_t n, FlatTerm *out,
                             size_t cap) {
    size_t nt = 0, ts = 0;
    int    d = 0;

    for (size_t k = 0; k < n; k++) {
        if (is_punct(&v[k], "(") || is_punct(&v[k], "[")) {
            d++;
        } else if (is_punct(&v[k], ")") || is_punct(&v[k], "]")) {
            if (d > 0) {
                d--;
            }
        } else if (d == 0 && is_punct(&v[k], "*")) {
            if (k > ts && nt < cap) {
                out[nt].start = ts;
                out[nt].len = k - ts;
                out[nt].sign = 1;
                nt++;
            }
            ts = k + 1;
        }
    }
    if (ts < n && nt < cap) {
        out[nt].start = ts;
        out[nt].len = n - ts;
        out[nt].sign = 1;
        nt++;
    }
    return nt;
}

/* 纯常量因子：单个整数字面量（括号已剥）。 */
static bool flat_const_value(Asm *a, const LangTok *v, size_t n, int64_t *out) {
    if (n != 1 || v[0].kind != LANG_TOK_NUMBER) {
        return false;
    }
    return asm_parse_int(a, v[0].text, out);
}

static bool nasm_dist_emit(Asm *a, FlatBuf *b, const LangTok *v, size_t n,
                           int64_t mul, int sign, bool scaled, bool *first);

/* 展开一个乘法项。mul 是外层已经分配下来的常数因子，sign 是整项的符号。 */
static bool nasm_dist_term(Asm *a, FlatBuf *b, const LangTok *v, size_t n,
                           int64_t mul, int sign, bool scaled, bool *first) {
    FlatTerm f[16];
    size_t   nf = flat_split_mul(v, n, f, 16);
    if (nf == 0 || nf > 16) {
        return false;
    }

    int64_t        prod = 1;    /* 常量因子之积 */
    const LangTok *reg = NULL;  /* 唯一的寄存器因子 */
    const LangTok *sym = NULL;  /* 唯一的符号因子（乘数为 1 时原样搬走） */
    const LangTok *grp = NULL;  /* 唯一的「括号加减组」因子 */
    size_t         grp_len = 0, ngrp = 0;
    bool           other = false;
    int            line = v[0].line, col = v[0].col;

    for (size_t i = 0; i < nf; i++) {
        const LangTok *fv = v + f[i].start;
        size_t         fn = f[i].len;
        int64_t        cv;
        strip_outer_parens(&fv, &fn);
        if (fn == 0) {
            return false;
        }
        if (flat_has_top_add(fv, fn)) {
            if (++ngrp > 1) {
                return false; /* `(a+1)*(b+1)` 展开成乘积，不是寻址方式 */
            }
            grp = fv;
            grp_len = fn;
            continue;
        }
        if (fn == 1 && fv[0].kind == LANG_TOK_IDENT && reg_lookup(fv[0].text)) {
            if (reg) {
                return false; /* `eax * ebx` 不是合法的比例变址 */
            }
            reg = fv;
            continue;
        }
        if (flat_const_value(a, fv, fn, &cv)) {
            prod *= cv;
            continue;
        }
        if (fn == 1 && fv[0].kind == LANG_TOK_IDENT && !sym) {
            /* 符号名：乘数为 1 时原样搬到展开后的序列里，这样
             * `[esi + sym + (ecx-16)*4]` 能分配开（乘数不为 1 时交回旧路径，
             * `sym*4` 的缩放规则由旧路径判）。 */
            sym = fv;
            continue;
        }
        other = true; /* 其余形状：原样交给旧路径 */
    }
    if (other) {
        return false;
    }
    if (grp) {
        if (reg) {
            return false;
        }
        if (nf < 2) {
            /* 括号组单独成项（`[eax - (128 + 4)]`）：括号只是分组，递归
             * 展开并把外层符号带进去——直接删括号会把 `a - (b + 4)` 变成
             * `a - b + 4`。 */
            return nasm_dist_emit(a, b, grp, grp_len, prod * mul, sign,
                                  scaled, first);
        }
        return nasm_dist_emit(a, b, grp, grp_len, prod * mul, sign, true,
                              first);
    }

    int64_t p = prod * mul;
    if (sym && p != 1) {
        return false; /* `sym*n` 的缩放不在这里分配 */
    }
    if (p < 0) {
        p = -p;
        sign = -sign;
    }
    if (!*first) {
        fb_push_punct(b, sign < 0 ? "-" : "+", line, col);
    } else if (sign < 0) {
        fb_push_punct(b, "-", line, col);
    }
    *first = false;
    if (sym) {
        if (b->n < b->cap) {
            b->v[b->n++] = *sym;
        } else {
            b->ovf = true;
            return false;
        }
        return true;
    }
    if (!reg) {
        fb_push_number(b, p, line, col);
        return true;
    }
    if (b->n < b->cap) {
        b->v[b->n++] = *reg;
    } else {
        b->ovf = true;
        return false;
    }
    /* 显式 `* 1` 也要留下：NASM 的 scalar_mult 对比例 1 同样打 NOTBASE
     * 标记（`[eax*1 + esi]` → base=esi、index=eax），省掉它就跟 NASM
     * 差两字节。scaled 记录「这个因子经过乘法分配」。 */
    if (p != 1 || scaled) {
        fb_push_punct(b, "*", line, col);
        fb_push_number(b, p, line, col);
    }
    return true;
}

/* 把整段地址展开成顶层加减项的平铺序列。 */
static bool nasm_dist_emit(Asm *a, FlatBuf *b, const LangTok *v, size_t n,
                           int64_t mul, int sign, bool scaled, bool *first) {
    FlatTerm t[16];
    strip_outer_parens(&v, &n);
    size_t nt = flat_split_add(v, n, t, 16);
    if (nt == 0 || nt > 16) {
        return false;
    }
    for (size_t i = 0; i < nt; i++) {
        if (!nasm_dist_term(a, b, v + t[i].start, t[i].len, mul,
                            sign * t[i].sign, scaled, first)) {
            return false;
        }
    }
    return true;
}

/* 地址里是否存在「括号内含加减、且括号紧邻 * 」的形状——只有这种形状
 * 需要分配，其余一律不碰，既有可编的写法不受影响。 */
static bool nasm_needs_distribute(const LangTok *v, size_t n) {
    for (size_t i = 0; i < n; i++) {
        if (!is_punct(&v[i], "(")) {
            continue;
        }
        int    d = 0;
        size_t close = n;
        bool   inner_add = false;
        for (size_t j = i; j < n; j++) {
            if (is_punct(&v[j], "(")) {
                d++;
            } else if (is_punct(&v[j], ")")) {
                if (--d == 0) {
                    close = j;
                    break;
                }
            } else if (d == 1 &&
                       (is_punct(&v[j], "+") || is_punct(&v[j], "-")) &&
                       j > i + 1) {
                inner_add = true;
            }
        }
        if (close >= n || !inner_add) {
            continue;
        }
        /* 需要分配的三类形状：`(...) * k`、`k * (...)`、以及
         * `- (...)`——减号后面直接删括号会把组内各项的符号弄反
         * （`a - (b + 4)` ≠ `a - b + 4`）。 */
        if ((close + 1 < n && is_punct(&v[close + 1], "*")) ||
            (i > 0 && is_punct(&v[i - 1], "*")) ||
            (i > 0 && is_punct(&v[i - 1], "-"))) {
            return true;
        }
    }
    return false;
}

static bool parse_mem_flat(Asm *a, const LangTok *v, size_t n, Operand *op);

/* 记下段超越（ADR-0084）：方括号外的 `es:[bx]` 与 nasm 方言方括号内的
 * `[es:bx]` 共用这一处校验，保证两种写法的门控完全一致——cpu 能力、
 * 长模式只认 fs/gs、整条指令最多一个。 */
static bool apply_seg_override(Asm *a, Operand *op, const RegDef *sr,
                               int line, int col) {
    if (op->seg) {
        diag_error_c_at("AS228", a->file, line, col,
                        "at most one segment override is allowed per "
                        "instruction");
        return false;
    }
    if (!reg_cpu_allows(a, sr, line, col)) {
        return false;
    }
    /* 长模式只认 FS/GS 两个段超越（SDM：CS/DS/ES/SS 的前缀在 64 位模式
     * 被忽略）。放行 FS/GS 是 TLS 与 per-CPU 访问的唯一写法（ADR-0031
     * D5）；其余四个报错而不是照编——编出去的前缀看着有用、实际无效，
     * 比直接拒绝更危险。 */
    if (a->bits == 64 && sr->code != 4 && sr->code != 5) {
        diag_error_c_at("AS056", a->file, line, col,
                        "segment override '%s:' has no effect in 64-bit "
                        "mode (only fs: and gs: are recognized)",
                        sr->name);
        return false;
    }
    op->seg = sr;
    return true;
}

/* 地址项解析入口：nasm 方言下先试着把「括号加减组 × 常数」分配开。
 * 展开失败就按原记号走旧路径（该报什么错就还报什么错）。 */
static bool parse_mem(Asm *a, const LangTok *v, size_t n, Operand *op) {
    /* ASM86：方括号就是内存操作数本身，判据已经由调用点给出；这里把
     * `[`/`]` 当分组剥掉，后续的项分割才能看见 `+` 与寄存器
     * （`SYMBOL[SI]`、`CS:[DI]+1`，ADR-0162 D2）。 */
    if (a->asm86) {
        LangTok *blk = (LangTok *)xmalloc((n ? n : 1) * sizeof *blk);
        size_t   m = 0;
        for (size_t i = 0; i < n; i++) {
            if (is_punct(&v[i], "[") || is_punct(&v[i], "]")) {
                continue;
            }
            blk[m++] = v[i];
        }
        bool ok = parse_mem_flat(a, blk, m, op);
        free(blk);
        return ok;
    }
    if (!a->nasm || n == 0) {
        return parse_mem_flat(a, v, n, op);
    }
    /* NASM 也接受把段超越写在方括号内（`[es:di]`，ADR-0084）。只认首位
     * 的段寄存器 + 冒号；`[bx+es:di]` 这类错位写法仍落到 parse_mem_flat
     * 的 AS029 拒收。剥掉前缀后递归，后续的 dword 强制与括号分配照旧。 */
    if (n >= 2 && v[0].kind == LANG_TOK_IDENT && is_punct(&v[1], ":")) {
        const RegDef *sr = reg_lookup(v[0].text);
        if (sr && sr->sreg) {
            if (!apply_seg_override(a, op, sr, v[0].line, v[0].col)) {
                return false;
            }
            return parse_mem(a, v + 2, n - 2, op);
        }
    }
    /* 括号内的地址尺寸强制：`lea rdi, [dword rdi - 2]` 在 NASM 里强制
     * disp32（哪怕 -2 装得进 disp8）。只认 `dword`——`qword` 是 64 位
     * 绝对地址（moffs），语料不用，仍按未知标识符报错（ADR-0074 D8）。 */
    if (v[0].kind == LANG_TOK_IDENT && strcasecmp(v[0].text, "dword") == 0 &&
        n > 1) {
        op->addr_force32 = true;
        v++;
        n--;
    }
    if (!nasm_needs_distribute(v, n)) {
        /* 括号只是分组（NASM 的 eval.c 直接消掉）：没有「括号组 × 常数」
         * 的形状时，去掉全部括号不改变语义。不去的话 `(ecx - 16)` 会被
         * 项解析器当成「不支持的寄存器表达式」（AS036）。 */
        bool paren = false;
        for (size_t i = 0; i < n; i++) {
            if (is_punct(&v[i], "(") || is_punct(&v[i], ")")) {
                paren = true;
                break;
            }
        }
        if (!paren) {
            return parse_mem_flat(a, v, n, op);
        }
        LangTok *blk = (LangTok *)xmalloc(n * sizeof *blk);
        size_t   m = 0;
        for (size_t i = 0; i < n; i++) {
            if (!is_punct(&v[i], "(") && !is_punct(&v[i], ")")) {
                blk[m++] = v[i];
            }
        }
        bool ok = parse_mem_flat(a, blk, m, op);
        free(blk);
        return ok;
    }
    size_t    cap = 2 * n + 8;
    LangTok  *blk = (LangTok *)xmalloc(cap * sizeof *blk);
    FlatBuf   b = {blk, 0, cap, a->pool, false};
    bool      first = true;
    if (!nasm_dist_emit(a, &b, v, n, 1, 1, false, &first) || b.n == 0 ||
        b.ovf) {
        /* 展开不了：原记号原样走旧路径（该报什么错还报什么错）。 */
        free(blk);
        return parse_mem_flat(a, v, n, op);
    }
    bool ok = parse_mem_flat(a, blk, b.n, op);
    free(blk);
    return ok;
}

static bool parse_mem_flat(Asm *a, const LangTok *v, size_t n, Operand *op) {
    if (n == 0) {
        diag_error_c_at("AS028", a->file, op->line, op->col,
                        "empty memory operand");
        return false;
    }
    /* 段超越只接受方括号外的写法（`es:[bx]`）。写成 Intel/MASM 风格的
     * `[es:bx]` 时给一条明确诊断，而不是落到「地址表达式里不能有寄存器」
     * ——后者会让使用者以为是寻址方式写错了。 */
    for (size_t k = 0; k + 1 < n; k++) {
        if (v[k].kind == LANG_TOK_IDENT && is_punct(&v[k + 1], ":")) {
            const RegDef *sr = reg_lookup(v[k].text);
            if (sr && sr->sreg) {
                diag_error_c_at("AS029", a->file, v[k].line, v[k].col,
                                "segment override must be written outside the "
                                "brackets ('%s:[...]')",
                                v[k].text);
                return false;
            }
        }
    }
    op->kind = OP_MEM;
    op->scale = 1;

    /* NASM 的 NOTBASE hint（`asm/eval.c:scalar_mult`）：被乘过比例的寄存器
     * 不能当基址，哪怕比例是 1——`[eax*1 + esi]` 编成 base=esi、index=eax。
     * 见项循环末尾的互换。 */
    const RegDef *scaled_base = NULL;

    if (v[0].kind == LANG_TOK_IDENT && strcasecmp(v[0].text, "rel") == 0) {
        if (a->bits != 64) {
            diag_error_c_at("AS030", a->file, v[0].line, v[0].col,
                            "'rel' is only available in 64-bit mode");
            return false;
        }
        if (n == 1) {
            diag_error_c_at("AS031", a->file, v[0].line, v[0].col,
                            "'rel' requires an address expression");
            return false;
        }
        for (size_t k = 1; k < n; k++) {
            if (v[k].kind == LANG_TOK_IDENT && reg_lookup(v[k].text)) {
                diag_error_c_at("AS032", a->file, v[k].line, v[k].col,
                                "registers are not allowed with 'rel'");
                return false;
            }
        }
        LangExpr *e = NULL;
        if (!asm_parse_expr(a, v + 1, n - 1, &e)) {
            return false;
        }
        op->rip_rel = true;
        op->disp = e;
        op->disp_has_symbol = expr_has_symbol(a, e);
        return true;
    }

    if (v[0].kind == LANG_TOK_IDENT && strcasecmp(v[0].text, "abs") == 0) {
        if (n == 1) {
            diag_error_c_at("AS033", a->file, v[0].line, v[0].col,
                            "'abs' requires an address expression");
            return false;
        }
        for (size_t k = 1; k < n; k++) {
            if (v[k].kind == LANG_TOK_IDENT && reg_lookup(v[k].text)) {
                diag_error_c_at("AS034", a->file, v[k].line, v[k].col,
                                "registers are not allowed with 'abs'");
                return false;
            }
        }
        LangExpr *e = NULL;
        if (!asm_parse_expr(a, v + 1, n - 1, &e)) {
            return false;
        }
        op->rip_rel = false; /* 显式绝对 */
        op->disp = e;
        op->disp_has_symbol = expr_has_symbol(a, e);
        return true;
    }

    /* NASM 里括号只是分组，`[(eax) + 8]`、`[((esi) + (1) * 8 * (2))]` 与
     * 去掉括号的写法完全等价（NASM 的表达式求值直接消掉括号）。这里把
     * 「包住整段」的最外层括号剥掉，让下面的项分割能看见 + / - 与寄存器；
     * 只剥配对的整层，`[(a+b)*2]` 这类不动。ADR-0074 D3 */
    if (a->nasm) {
        strip_outer_parens(&v, &n);
    }

    Term *terms = (Term *)xmalloc((n + 1) * sizeof *terms);
    size_t nt = 0, ts = 0;
    int    sign = 1, depth = 0;

    for (size_t k = 0; k <= n; k++) {
        if (k == n) {
            if (k > ts) {
                terms[nt].start = ts;
                terms[nt].len = k - ts;
                terms[nt].sign = sign;
                nt++;
            } else {
                diag_error_c_at("AS035", a->file, v[0].line, v[0].col,
                                "incomplete memory operand");
                free(terms);
                return false;
            }
            break;
        }
        if (is_punct(&v[k], "(") || is_punct(&v[k], "[")) {
            depth++;
            continue;
        }
        if (is_punct(&v[k], ")") || is_punct(&v[k], "]")) {
            if (depth > 0) {
                depth--;
            }
            continue;
        }
        if (depth == 0 && k > ts &&
            (is_punct(&v[k], "+") || is_punct(&v[k], "-"))) {
            terms[nt].start = ts;
            terms[nt].len = k - ts;
            terms[nt].sign = sign;
            nt++;
            sign = is_punct(&v[k], "-") ? -1 : 1;
            ts = k + 1;
        }
    }

    LangTok *dt = (LangTok *)xmalloc((2 * n + 2) * sizeof *dt);
    size_t   dn = 0;
    bool     first_const = true;
    int      nconst = 0; /* 纯常量项个数（判 NASM 的 EAH_SUMMED，见收尾处） */

    for (size_t t = 0; t < nt; t++) {
        const LangTok *tv = v + terms[t].start;
        size_t         tn = terms[t].len;

        /* 项内的冗余括号先剥掉：`((edx))` → `edx`、`(rcx) * 4` 的左侧
         * 取到的是 `(rcx)`。只在本方言内剥，默认方言维持原判。 */
        if (a->nasm) {
            strip_outer_parens(&tv, &tn);
        }

        size_t star = SIZE_MAX;
        int    d = 0;
        bool   multi_star = false;
        for (size_t k = 0; k < tn; k++) {
            if (is_punct(&tv[k], "(") || is_punct(&tv[k], "[")) {
                d++;
            } else if (is_punct(&tv[k], ")") || is_punct(&tv[k], "]")) {
                if (d > 0) {
                    d--;
                }
            } else if (d == 0 && is_punct(&tv[k], "*")) {
                if (star != SIZE_MAX) {
                    multi_star = true;
                } else {
                    star = k;
                }
            }
        }

        const RegDef *r = NULL;
        int           scale = 1;
        bool          is_reg = false;
        bool          has_scale = false;

        if (a->nasm && nasm_paren_reg(tv, tn, &r)) {
            /* [(eax)]：括号里的寄存器，等价 [eax]。 */
            is_reg = true;
        } else if (star != SIZE_MAX && !multi_star) {
            const RegDef *rl = NULL, *rr = NULL;
            if (slice_index_reg(tv, star, &rl) && tn - star - 1 > 0) {
                if (!eval_scale(a, tv + star + 1, tn - star - 1, &scale)) {
                    free(dt);
                    free(terms);
                    return false;
                }
                r = rl;
                is_reg = true;
                has_scale = true;
            } else if (slice_index_reg(tv + star + 1, tn - star - 1, &rr) &&
                       star > 0) {
                if (!eval_scale(a, tv, star, &scale)) {
                    free(dt);
                    free(terms);
                    return false;
                }
                r = rr;
                is_reg = true;
                has_scale = true;
            } else if (slice_has_reg(tv, tn)) {
                diag_error_c_at("AS036", a->file, tv[0].line, tv[0].col,
                                "unsupported register expression in memory "
                                "operand");
                free(dt);
                free(terms);
                return false;
            }
        } else if (slice_index_reg(tv, tn, &r)) {
            is_reg = true;
        } else if (slice_has_reg(tv, tn)) {
            diag_error_c_at("AS036", a->file, tv[0].line, tv[0].col,
                            "unsupported register expression in memory operand");
            free(dt);
            free(terms);
            return false;
        }

        if (is_reg) {
            if (terms[t].sign < 0) {
                diag_error_c_at("AS037", a->file, tv[0].line, tv[0].col,
                                "address register cannot be negated");
                free(dt);
                free(terms);
                return false;
            }
            /* VSIB：向量寄存器只能作变址（含无基址形式 [xmm2]），不能作
             * 基址；也不受"地址寄存器必须 64 位"与"rsp/r12 不能作变址"
             * 两条约束限制——那两条是 GPR 的 SIB 约束（NASM 同此行为，
             * `[rax+xmm4]` 合法）。 */
            if (r->width == 16 || r->width == 32 || r->width == 64) {
                if (op->index) {
                    diag_error_c_at("AS038", a->file, tv[0].line, tv[0].col,
                                    "too many registers in memory operand");
                    free(dt);
                    free(terms);
                    return false;
                }
                op->index = r;
                op->vsib = true;
                if (has_scale) {
                    op->scale = scale;
                }
                continue;
            }
            /* 段寄存器不是地址寄存器：本仓没有 [es:...] 之外的形式。 */
            if (r->sreg) {
                diag_error_c_at("AS039", a->file, tv[0].line, tv[0].col,
                                "segment registers cannot be used as address "
                                "registers");
                free(dt);
                free(terms);
                return false;
            }
            /* 地址尺寸由操作数决定（ADR-0023 D1）。16 位与 32 位模式都能
             * 用 16 位或 32 位地址寄存器（跨尺寸由 0x67 表达），64 位模式
             * 只能用 32 或 64 位（长模式没有 16 位寻址）。16 位寻址只有
             * bx/bp/si/di 四者，组合受 ModRM 的 8 种 rm 编码约束
             * （SDM 表 2-2），没有比例变址；32 位寻址是任意 GPR 加 SIB。 */
            if (a->bits == 64) {
                if (r->width == 2) {
                    diag_error_c_at("AS040", a->file, tv[0].line, tv[0].col,
                                    "16-bit addressing is not available in "
                                    "64-bit mode");
                    free(dt);
                    free(terms);
                    return false;
                }
                if (r->width != 4 && r->width != 8) {
                    diag_error_c_at("AS041", a->file, tv[0].line, tv[0].col,
                                    "address register must be a 32- or 64-bit "
                                    "general register");
                    free(dt);
                    free(terms);
                    return false;
                }
            } else {
                if (r->width == 8) {
                    diag_error_c_at("AS042", a->file, tv[0].line, tv[0].col,
                                    "64-bit address register is not available "
                                    "in %d-bit mode",
                                    a->bits);
                    free(dt);
                    free(terms);
                    return false;
                }
                if (r->width == 2) {
                    int c3 = r->code & 7;
                    if (c3 != 3 && c3 != 5 && c3 != 6 && c3 != 7) {
                        diag_error_c_at("AS043", a->file, tv[0].line, tv[0].col,
                                        "address register must be bx, bp, si "
                                        "or di in 16-bit mode");
                        free(dt);
                        free(terms);
                        return false;
                    }
                    if (has_scale && scale != 1) {
                        diag_error_c_at("AS044", a->file, tv[0].line, tv[0].col,
                                        "scaled index is not available in 16-bit "
                                        "addressing");
                        free(dt);
                        free(terms);
                        return false;
                    }
                    has_scale = false;
                } else if (r->width == 4) {
                    if (a->bits == 16 && r->code >= 8) {
                        /* 16 位模式没有 REX，r8d..r15d 编不出来。 */
                        diag_error_c_at("AS045", a->file, tv[0].line, tv[0].col,
                                        "register '%s' is not available in "
                                        "16-bit mode",
                                        r->name);
                        free(dt);
                        free(terms);
                        return false;
                    }
                } else {
                    diag_error_c_at("AS046", a->file, tv[0].line, tv[0].col,
                                    "address register must be a 16- or 32-bit "
                                    "general register in %d-bit mode",
                                    a->bits);
                    free(dt);
                    free(terms);
                    return false;
                }
            }
            if (has_scale) {
                /* index 字段只有 3 位、值 4 表示「无变址」，故 esp/rsp
                 * 不能作变址；r12 是 12 号（REX.X 给第 4 位），合法——
                 * 判据只能是 code == 4，不能写成 (code & 7) == 4。 */
                if (r->code == 4) {
                    diag_error_c_at("AS047", a->file, tv[0].line, tv[0].col,
                                    "rsp/r12 cannot be an index register");
                    free(dt);
                    free(terms);
                    return false;
                }
                if (op->index) {
                    diag_error_c_at("AS038", a->file, tv[0].line, tv[0].col,
                                    "too many registers in memory operand");
                    free(dt);
                    free(terms);
                    return false;
                }
                if (scale == 1 && !op->base) {
                    /* [reg*1] 与 [reg] 同义：按基址编，省掉 SIB + disp32
                     * （NASM 同此）。否则 base=101 无基址形式还要拖一个
                     * disp32，白长 5 字节。显式乘过比例的记下来，若后面
                     * 还有第二个寄存器，NASM 会把基址位让给它。 */
                    op->base = r;
                    if (a->nasm) {
                        scaled_base = r;
                    }
                } else if (!op->base && (scale == 2 || scale == 3 ||
                                         scale == 5 || scale == 9)) {
                    /* [reg*s]（s∈{2,3,5,9}）≡ [reg + reg*(s-1)]：base 与
                     * index 取同一寄存器、比例降到 s-1（1/2/4/8，正是 SIB
                     * 能直接表达的四个值），于是省掉「无基址 + disp32」的
                     * 4 字节（ADR-0032 D2）。r12 仍合法：SIB 的 index 字段
                     * 4 在 REX.X=1 时才表示 r12，build_rex 会按 code>=8 发
                     * X；rsp/esp 已在上面按 code==4 拦掉。 */
                    op->base = r;
                    op->index = r;
                    op->scale = scale - 1;
                } else if (op->base &&
                           (scale == 3 || scale == 5 || scale == 9)) {
                    /* 有基址时 3/5/9 表达不了（一个 base + 一个带比例
                     * index 加起来最多是「base + 2/4/8×index」）。 */
                    diag_error_c_at("AS048", a->file, tv[0].line, tv[0].col,
                                    "address scale %d cannot be encoded with a "
                                    "base register (only 1, 2, 4, 8)",
                                    scale);
                    free(dt);
                    free(terms);
                    return false;
                } else {
                    op->index = r;
                    op->scale = scale;
                }
            } else if (!op->base) {
                op->base = r;
            } else if (!op->index) {
                op->index = r;
            } else {
                diag_error_c_at("AS038", a->file, tv[0].line, tv[0].col,
                                "too many registers in memory operand");
                free(dt);
                free(terms);
                return false;
            }
        } else {
            /* 纯常量项（项内没有标识符）：NASM 的 add_vectors 合并两个同类
             * 项时把 hint 置成 EAH_SUMMED（asm/eval.c 开头），此后 base 不再
             * 按源序取首个寄存器。数量在收尾处用。 */
            bool    has_sym = false;
            int64_t cv0 = 0;
            for (size_t k = 0; k < tn; k++) {
                /* equ 常量与 struc 成员在 NASM 里是**绝对符号**，求值时
                 * 落成 EXPR_SIMPLE，与普通数字同类型——它们也算「常量项」，
                 * 两个常量项同样会触发 EAH_SUMMED。 */
                if (tv[k].kind == LANG_TOK_IDENT &&
                    !asm_equ_find(a, tv[k].text, &cv0)) {
                    has_sym = true;
                    break;
                }
            }
            if (!has_sym) {
                nconst++;
            }
            if (!first_const) {
                push_punct(dt, &dn, terms[t].sign < 0 ? "-" : "+",
                           tv[0].line, tv[0].col);
            } else if (terms[t].sign < 0) {
                push_punct(dt, &dn, "-", tv[0].line, tv[0].col);
            }
            for (size_t k = 0; k < tn; k++) {
                dt[dn++] = tv[k]; /* 借用记号原文 */
            }
            first_const = false;
        }
    }

    /* NASM 的 base/index 互换（`asm/assemble.c` 的 "swap if hints say so"）：
     * 显式乘过 1 的寄存器不作基址，两个寄存器都在、比例是 1 时把它换到
     * 变址位。`[eax*1 + esi]` 因此编成 base=esi、index=eax（`8A 14 06`），
     * 与 NASM 逐字节相同。语义等价，但不换就与 NASM 差两字节。 */
    if (a->nasm && scaled_base && op->index && op->base == scaled_base &&
        !op->vsib && op->scale == 1 &&
        op->index->width == scaled_base->width) {
        const RegDef *sw = op->base;
        op->base = op->index;
        op->index = sw;
    }

    /* EAH_SUMMED 之后 NASM 不再按源序取基址：`asm/parser.c: parse_mref`
     * 遍历按类型排好序的表达式向量，第一个无比例的 GPR 当基址。位移里有
     * 两个以上常量项时 hint 被置成 SUMMED（`asm/eval.c` 的 add_vectors），
     * 于是 `[esi + (ecx - 16) + 0x400]` 编成 base=ecx、index=esi——不按这条
     * 走就跟 NASM 差一个 SIB 字节。
     *
     * 取哪个作基址由**寄存器名**定：实测 NASM 3.02 取名字字典序小的那个
     * （`[rbx+r9]` → base=r9，`[r10+r8]` → base=r10，`[esi+edi]` → base=edi），
     * 与编码号、与 regs.dat 的枚举顺序都不一致——regs.dat 本身是字母序，
     * 所以 64 位下「按枚举序」看起来也对，换到 32 位就错。esp/rsp 例外：
     * 它作不了变址，恒当基址（下面的专用分支）。 */
    if (a->nasm && nconst >= 2 && op->base && op->index && !op->vsib &&
        op->scale == 1 && !scaled_base &&
        op->base->width == op->index->width &&
        strcmp(op->base->name, op->index->name) > 0) {
        const RegDef *sw = op->base;
        op->base = op->index;
        op->index = sw;
    }

    /* 一条 ModRM 只有一种地址尺寸：16 位与 32 位地址寄存器不能混用
     * （[bx+eax] 在 NASM 是 impossible combination of address sizes）。 */
    if (op->base && op->index && !op->vsib &&
        op->base->width != op->index->width) {
        diag_error_c_at("AS049", a->file, op->line, op->col,
                        "address registers in a memory operand must have the "
                        "same size");
        lang_expr_free(op->disp);
        op->disp = NULL;
        free(dt);
        free(terms);
        return false;
    }

    /* SIB 的 index 字段表示「无变址」时值是 4，所以 esp/rsp 作不了变址；
     * 但 [eax+esp]、[rax+rsp] 是自然写法，把它们换到 base 位即可
     * （[eax+esp] → base=esp、index=eax，与 NASM 一致）。 */
    if (op->base && op->index && !op->vsib && op->index->code == 4) {
        if (op->base->code == 4) {
            diag_error_c_at("AS050", a->file, op->line, op->col,
                            "esp/rsp cannot appear twice in a memory operand");
            lang_expr_free(op->disp);
            op->disp = NULL;
            free(dt);
            free(terms);
            return false;
        }
        const RegDef *swap_r = op->base;
        op->base = op->index;
        op->index = swap_r;
    }

    /* 16 位寻址的寄存器组合校验（SDM 表 2-2 的 8 种 rm 形态之外一律拒绝）。 */
    if (op->base && op->index && op->base->width == 2) {
        int c0 = op->base->code & 7;
        int c1 = op->index->code & 7;
        if (c0 > c1) {
            int t = c0;
            c0 = c1;
            c1 = t;
        }
        bool ok_pair = (c0 == 3 && (c1 == 6 || c1 == 7)) ||
                       (c0 == 5 && (c1 == 6 || c1 == 7));
        if (!ok_pair) {
            diag_error_c_at("AS051", a->file, op->line, op->col,
                            "invalid 16-bit address combination; use one of bx, "
                            "bp, si, di, bx+si, bx+di, bp+si, bp+di");
            lang_expr_free(op->disp);
            op->disp = NULL;
            free(dt);
            free(terms);
            return false;
        }
    }

    if (dn > 0) {
        LangExpr *e = NULL;
        if (!asm_parse_expr(a, dt, dn, &e)) {
            free(dt);
            free(terms);
            return false;
        }
        op->disp = e;
        op->disp_has_symbol = expr_has_symbol(a, e);
    }
    /* 无基址/变址 + 位移含符号的默认寻址。**只有 bits 64 有 RIP-relative**
     * （ADR-0048 D3）：32 位下 `[sym]` 始终是绝对 disp32。对象格式原本
     * 默认 RIP-relative；NASM 方言显式 `default abs` 关掉它，`default rel`
     * 则让 flat binary 也走相对（ADR-0083 D3）。未声明时保持原口径。 */
    bool obj_rel = lang_fmt_is_obj(a->format) && a->bits == 64;
    bool nasm_rel = a->nasm && a->bits == 64 && a->default_mode == 1;
    bool nasm_abs = a->nasm && a->default_mode == 0;
    /* `wrt ..gotpc` 强制隐式绝对（ADR-0090 D3）：NASM 的隐式默认就是 abs
     * （`-w+implicit-abs-deprecated` 只是警告），而 tatum 对象格式默认
     * rip-relative。带修饰的裸 `[sym]` 必须与 NASM 同形，否则连操作码都
     * 不同；显式 `default rel` 仍尊重用户的相对意图（走 GOTPCREL）。 */
    bool wrt_abs = op->disp && expr_has_wrt(op->disp) && !nasm_rel;
    if (!op->base && !op->index && op->disp_has_symbol &&
        !wrt_abs && (nasm_rel || (obj_rel && !nasm_abs))) {
        op->rip_rel = true;
    } else if (!a->nasm && lang_fmt_is_obj(a->format) &&
               (op->base || op->index) && op->disp_has_symbol) {
        /* D8：带寄存器的符号位移不支持。nasm 方言下这条路放开——NASM 在
         * 这里发绝对 disp32 + R_X86_64_32S（32 位格式映射成 R_386_32），
         * 与 `[reg + sym + idx*scale]` 的编码一致（ADR-0074 D8）。 */
        diag_error_c_at("AS052", a->file, op->line, op->col,
                        "symbol displacement with a base or index register is "
                        "not supported");
        lang_expr_free(op->disp);
        op->disp = NULL;
        free(dt);
        free(terms);
        return false;
    }
    free(dt);
    free(terms);
    return true;
}

static bool parse_decorators(Asm *a, const LangTok *v, size_t *pi,
                                 size_t n, Operand *op);

static bool parse_operand(Asm *a, const LangTok *v, size_t n, Operand *op) {
    memset(op, 0, sizeof *op);
    if (n == 0) {
        diag_error_c_at("AS053", a->file, 0, 0, "missing operand");
        return false;
    }
    op->line = v[0].line;
    op->col = v[0].col;

    size_t i = 0;
    /* 操作数修饰符：`far` 与宽度/strict 前缀可任意顺序出现在操作数前
     * （`far dword [bx]` 与 `dword far [bx]` 等价）。`far` 的合法性由
     * 后面的形式匹配决定（只有 m16:16 与远指针接受它）。 */
    while (i < n && v[i].kind == LANG_TOK_IDENT) {
        if (!op->far && i + 1 < n && strcasecmp(v[i].text, "far") == 0) {
            op->far = true;
            i++;
            continue;
        }
        /* NASM 的分支距离修饰：`jz short .l` / `jmp near .l`。它决定分支
         * 用 rel8 还是 rel16/32 编码，属于**编码强制**而不是提示——NASM
         * 对 `jz near .x` 即使目标近在眼前也发 0F 84。只在 NASM 方言下
         * 认（默认方言保留「short/near 是普通标识符」的既有语义）。 */
        if ((a->nasm || a->asm86) && !op->br_dist && i + 1 < n &&
            (strcasecmp(v[i].text, "short") == 0 ||
             strcasecmp(v[i].text, "near") == 0)) {
            op->br_dist = strcasecmp(v[i].text, "short") == 0 ? 1 : 2;
            i++;
            continue;
        }
        int w = width_prefix(v[i].text);
        if (w && !op->width) {
            op->width = w;
            if (a->nasm) {
                /* NASM 允许立即数也带宽度声明（`sub esp, byte 4`）。它与
                 * tatum 的 `strict byte` 不同：只约束形式选择，不禁止
                 * 优化——由 insn_imm_selectable 按 decl_w 判。ADR-0074 D3 */
                op->decl_w = w;
            }
            i++;
            continue;
        }
        if (!op->strict && i + 1 < n &&
            strcasecmp(v[i].text, "strict") == 0) {
            /* strict <width>：强制指定立即数编码宽度。单独出现的
             * strict 标识符按普通符号处理（允许同名标签）。 */
            w = width_prefix(v[i + 1].text);
            if (!w) {
                diag_error_c_at("AS054", a->file, v[i].line, v[i].col,
                                "'strict' must be followed by byte/word/dword/"
                                "qword");
                return false;
            }
            op->strict = true;
            op->width = w;
            i += 2;
            continue;
        }
        break;
    }
    /* ASM86 的 `BYTE PTR ...` / `WORD PTR ...`：宽度词之后可跟 `PTR`，
     * 它只是 Intel 写法的修饰，不参与编码（ADR-0162 D2）。 */
    if (a->asm86 && op->width && i < n && v[i].kind == LANG_TOK_IDENT &&
        strcasecmp(v[i].text, "ptr") == 0) {
        i++;
    }
    /* ASM86：`CALL/JMP DWORD PTR mem` 表示 16:16 远指针（不是 32 位近
     * 调用），按 far m16:16 编码（ADR-0163）。 */
    if (a->asm86 && a->bits == 16 && a->asm86_branch && op->width == 4) {
        op->far = true;
        op->width = 2;
    }
    if (i >= n) {
        diag_error_c_at("AS055", a->file, v[0].line, v[0].col,
                        "size prefix requires a memory operand");
        return false;
    }
    /* 段超越前缀：`es:[bx]`（段寄存器写在方括号外）。只允许段寄存器
     * + 紧跟的内存操作数，整条指令最多一个（发射前统一校验）。 */
    if (i + 1 < n && v[i].kind == LANG_TOK_IDENT && is_punct(&v[i + 1], ":")) {
        const RegDef *sr = reg_lookup(v[i].text);
        if (sr && sr->sreg) {
            if (!apply_seg_override(a, op, sr, v[i].line, v[i].col)) {
                return false;
            }
            i += 2;
            if (i >= n || !is_punct(&v[i], "[")) {
                /* ASM86 允许段超越直接跟裸表达式（`MOV ES:NMI_PTR,AX`、
                 * `XLAT CS:K11`），按无基址内存操作数处理（ADR-0162 D2）。 */
                if (a->asm86 && i < n) {
                    /* `seg:[...]`、`seg:sym[reg]`、`seg:sym` 都是内存
                     * 操作数（ADR-0162 D2）。 */
                    if (is_punct(&v[i], "[")) {
                        return parse_mem(a, v + i, n - i, op);
                    }
                    if (v[i].kind == LANG_TOK_IDENT && i + 1 < n &&
                        is_punct(&v[i + 1], "[")) {
                        LangTok *tmp =
                            (LangTok *)xmalloc((n - i + 1) * sizeof *tmp);
                        tmp[0] = v[i];
                        tmp[1].kind = LANG_TOK_PUNCT;
                        tmp[1].text = "+";
                        tmp[1].line = v[i].line;
                        tmp[1].col = v[i].col;
                        for (size_t k = i + 1; k < n; k++) {
                            tmp[k - i + 1] = v[k];
                        }
                        bool okm = parse_mem(a, tmp, n - i + 1, op);
                        free(tmp);
                        if (!op->width && !a->asm86_no_width) {
                            op->width = asm86_width_find(a, v[i].text);
                        }
                        return okm;
                    }
                    LangExpr *e = NULL;
                    if (!asm_parse_expr(a, v + i, n - i, &e)) {
                        return false;
                    }
                    op->kind = OP_MEM;
                    op->scale = 1;
                    op->disp = e;
                    op->disp_has_symbol = expr_has_symbol(a, e);
                    if (!op->width && !a->asm86_no_width) {
                        op->width = asm86_width_of_expr(a, e);
                    }
                    return true;
                }
                diag_error_c_at("AS057", a->file, v[i - 2].line, v[i - 2].col,
                                "segment override requires a memory operand");
                return false;
            }
        }
    }
    /* `far` 只允许修饰内存操作数与远指针（<seg>:<off>）。寄存器/栈寄存器
     * 在这里提前拦掉，否则会落到「操作数类型不符」这类误导性诊断。 */
    if (op->far && i < n && v[i].kind == LANG_TOK_IDENT) {
        const RegDef *rr = reg_lookup(v[i].text);
        if (rr || x87_name_index(v[i].text) >= 0) {
            diag_error_c_at("AS058", a->file, v[i].line, v[i].col,
                            "'far' requires a memory operand or a "
                            "<segment>:<offset> pointer");
            return false;
        }
    }
    if (op->strict && is_punct(&v[i], "[")) {
        diag_error_c_at("AS059", a->file, v[i].line, v[i].col,
                        "'strict' requires an immediate operand");
        return false;
    }
    /* ASM86 的 `symbol[reg]`（MASM 把符号写在方括号外）：等价于
     * `[symbol+reg]`。插入一个顶层 `+` 再交给通用地址解析（ADR-0162）。 */
    if (a->asm86 && v[i].kind == LANG_TOK_IDENT && i + 1 < n &&
        is_punct(&v[i + 1], "[")) {
        LangTok *tmp = (LangTok *)xmalloc((n - i + 1) * sizeof *tmp);
        tmp[0] = v[i];
        tmp[1].kind = LANG_TOK_PUNCT;
        tmp[1].text = "+";
        tmp[1].line = v[i].line;
        tmp[1].col = v[i].col;
        for (size_t k = i + 1; k < n; k++) {
            tmp[k - i + 1] = v[k];
        }
        bool okm = parse_mem(a, tmp, n - i + 1, op);
        if (okm && !op->width && !a->asm86_no_width) {
            op->width = asm86_width_find(a, v[i].text);
        }
        free(tmp);
        return okm;
    }
    if (is_punct(&v[i], "[")) {
        /* ASM86 允许方括号后继续加减（`CS:[DI]+1`）：整段交给地址解析。 */
        if (a->asm86) {
            return parse_mem(a, v + i, n - i, op);
        }
        size_t close = n;
        int    depth = 0;
        for (size_t k = i; k < n; k++) {
            if (is_punct(&v[k], "(") || is_punct(&v[k], "[")) {
                depth++;
            } else if (is_punct(&v[k], ")") || is_punct(&v[k], "]")) {
                depth--;
                if (depth == 0) {
                    close = k;
                    break;
                }
            }
        }
        if (close == n) {
            diag_error_c_at("AS060", a->file, v[i].line, v[i].col,
                            "unterminated memory operand");
            return false;
        }
        if (!parse_mem(a, v + i + 1, close - i - 1, op)) {
            return false;
        }
        i = close + 1;
        if (!parse_decorators(a, v, &i, n, op)) {
            return false;
        }
        if (i != n) {
            diag_error_c_at("AS061", a->file, v[i].line, v[i].col,
                            "unexpected token after memory operand");
            return false;
        }
        return true;
    }
    /* NASM 方言下宽度前缀也用于立即数（`sub esp, byte 4`），成立与否由
     * insn_imm_selectable 按 decl_w 判；寄存器操作数仍不接受前缀。 */
    if (op->width && !op->strict && !a->nasm && !a->asm86) {
        diag_error_c_at("AS055", a->file, v[0].line, v[0].col,
                        "size prefix requires a memory operand");
        return false;
    }
    if (op->decl_w && v[i].kind == LANG_TOK_IDENT &&
        (x87_name_index(v[i].text) >= 0 || reg_lookup(v[i].text))) {
        diag_error_c_at("AS055", a->file, v[0].line, v[0].col,
                        "size prefix requires a memory or immediate operand");
        return false;
    }
    if (op->strict && v[i].kind == LANG_TOK_IDENT &&
        (x87_name_index(v[i].text) >= 0 || reg_lookup(v[i].text))) {
        diag_error_c_at("AS059", a->file, v[i].line, v[i].col,
                        "'strict' requires an immediate operand");
        return false;
    }
    /* ASM86 直接分支：除 16 位通用寄存器（间接跳转）外，裸名字一律
     * 当标签符号，哪怕它与 tatum 的扩展寄存器同名（K1 等）。 */
    if (a->asm86 && a->asm86_branch && v[i].kind == LANG_TOK_IDENT &&
        !asm86_indirect_jump_reg(v[i].text)) {
        LangExpr *e = NULL;
        if (!asm_parse_expr(a, v + i, n - i, &e)) {
            return false;
        }
        op->kind = OP_IMM;
        op->imm = e;
        return true;
    }
    /* x87 栈寄存器：`st` 与 `st(0)` 等价（索引由括号给出），
     * `st0`..`st7` 是反汇编文本的写法（ADR-0031 D4）。 */
    if (v[i].kind == LANG_TOK_IDENT && x87_name_index(v[i].text) >= 0) {
        int idx = x87_name_index(v[i].text);
        if (idx == 0 && strcasecmp(v[i].text, "st") == 0 && i + 1 < n) {
            int64_t iv;
            if (i + 4 != n || !is_punct(&v[i + 1], "(") ||
                v[i + 2].kind != LANG_TOK_NUMBER || !is_punct(&v[i + 3], ")")) {
                diag_error_c_at("AS062", a->file, v[i].line, v[i].col,
                                "invalid x87 register; expected st, st(0) to "
                                "st(7), or st0 to st7");
                return false;
            }
            if (!lang_parse_int(v[i + 2].text, &iv) || iv < 0 || iv > 7) {
                diag_error_c_at("AS063", a->file, v[i + 2].line, v[i + 2].col,
                                "x87 stack register index must be 0..7");
                return false;
            }
            idx = (int)iv;
        }
        op->kind = OP_ST;
        op->st = idx;
        return true;
    }
    if (v[i].kind == LANG_TOK_IDENT) {
        const RegDef *r = reg_lookup(v[i].text);
        if (r) {
            op->kind = OP_REG;
            op->reg = r;
            i++;
            if (!parse_decorators(a, v, &i, n, op)) {
                return false;
            }
            if (i != n) {
                diag_error_c_at("AS064", a->file, v[i].line, v[i].col,
                                "unexpected token after register operand");
                return false;
            }
            return true;
        }
    }
    /* 远指针立即数：<seg>:<offset>。**段必须是常量，偏移可以是常量表达式**
     * （含符号，求值为绝对地址——与 moffs/[disp] 同口径，ADR-0027 D1/D2）。
     * 段侧拒绝符号：标签的值是地址、段基是选择子，两者差一个 /16 的折算，
     * NASM 会直接拿绝对地址当段基编出字节（ADR-0027 D2 的刻意偏离）。
     * 偏移宽度只随模式（2/4 字节）、与值无关 → 两趟定长，值域在发射期判。 */
    {
        size_t colon = n;
        int    depth = 0;
        for (size_t k = i; k < n; k++) {
            if (is_punct(&v[k], "(") || is_punct(&v[k], "[")) {
                depth++;
            } else if (is_punct(&v[k], ")") || is_punct(&v[k], "]")) {
                depth--;
            } else if (depth == 0 && is_punct(&v[k], ":")) {
                colon = k;
                break;
            }
        }
        if (colon < n) {
            /* 远指针的偏移宽度随模式（bits 16 两字节、bits 32 四字节，
             * ADR-0024 §8.2）。长模式的 EA/9A 是 ptr16:64，属另一件事，
             * 这里一律拒绝。 */
            if (a->bits == 64) {
                diag_error_c_at("AS065", a->file, v[colon].line, v[colon].col,
                                "far pointer is not available in 64-bit mode");
                return false;
            }
            if (colon == i || colon + 1 >= n) {
                diag_error_c_at("AS066", a->file, v[colon].line, v[colon].col,
                                "far pointer requires '<segment>:<offset>'");
                return false;
            }
            LangExpr *se = NULL, *oe = NULL;
            if (!asm_parse_expr(a, v + i, colon - i, &se)) {
                return false;
            }
            if (!asm_parse_expr(a, v + colon + 1,
                                        n - colon - 1, &oe)) {
                lang_expr_free(se);
                return false;
            }
            if (expr_has_symbol(a, se)) {
                diag_error_c_at("AS067", a->file, v[colon].line, v[colon].col,
                                "far pointer segment must be a constant "
                                "(0..0xFFFF); a label's value is an address, "
                                "not a segment selector");
                lang_expr_free(se);
                lang_expr_free(oe);
                return false;
            }
            op->kind = OP_FARPTR;
            op->fp_seg = se;
            op->fp_off = oe;
            return true;
        }
    }
    if (op->far) {
        diag_error_c_at("AS058", a->file, v[0].line, v[0].col,
                        "'far' requires a memory operand or a "
                        "<segment>:<offset> pointer");
        return false;
    }
    LangExpr *e = NULL;
    if (!asm_parse_expr(a, v + i, n - i, &e)) {
        return false;
    }
    /* ASM86：裸数据符号是**内存操作数**（`MOV BX,RESET_FLAG`、
     * `INC MFG_TST`、`MOV AL,NEC_STATUS+3`），不是立即数；直接分支/调用
     * 的目标仍按立即数（`asm86_branch`）。带宽度前缀且表达式含符号时同样
     * 按内存处理（`BYTE PTR EQUIP_FLAG+1`）。`EQU`/段名是常量，
     * `OFFSET`/`SEG` 取地址也按立即数。 */
    if (a->asm86 && !a->asm86_branch &&
        ((op->width > 0 && expr_has_symbol(a, e)) ||
         asm86_expr_refs_data_label(a, e))) {
        op->kind = OP_MEM;
        op->scale = 1;
        op->disp = e;
        op->disp_has_symbol = expr_has_symbol(a, e);
        if (!op->width && !a->asm86_no_width) {
            op->width = asm86_width_of_expr(a, e);
        }
        return true;
    }
    op->kind = OP_IMM;
    op->imm = e;
    return true;
}

/* 解析 {k1}..{k7}{z} 装饰符（EVEX 形式生效，匹配阶段限制）。
 * 语法：寄存器/内存操作数后可跟零或一个掩码 {kN}（N=1..7）与可选
 * {z}（零合并，必须与掩码同时出现）。 */
static bool parse_decorators(Asm *a, const LangTok *v, size_t *pi, size_t n,
                             Operand *op) {
    size_t i = *pi;
    bool   seen_mask = false, seen_z = false;

    while (i < n && is_punct(&v[i], "{")) {
        /* 收集到配对 '}' 的全部记号并拼接文本（如 rn-sae 词法上是
         * IDENT '-' IDENT 三个记号），再按整体文本识别。 */
        size_t j = i + 1;
        char   buf[16];
        size_t blen = 0;
        while (j < n && !is_punct(&v[j], "}")) {
            for (const char *q = v[j].text; *q && blen + 1 < sizeof buf;
                 q++) {
                buf[blen++] = *q;
            }
            j++;
        }
        if (j >= n) {
            diag_error_c_at("AS068", a->file, v[i].line, v[i].col,
                            "unterminated decorator");
            return false;
        }
        buf[blen] = '\0';
        const LangTok *t = &v[i + 1];

        if (strcasecmp(buf, "z") == 0) {
            if (seen_z) {
                diag_error_c_at("AS069", a->file, t->line, t->col,
                                "duplicate '{z}' decorator");
                return false;
            }
            seen_z = true;
        } else if (strncmp(buf, "1to", 3) == 0) {
            int bcst_n = 0;
            if (buf[3] >= '1' && buf[3] <= '9' && buf[4] == '\0') {
                bcst_n = buf[3] - '0';
            } else if (buf[3] >= '0' && buf[3] <= '9' && buf[4] >= '0' &&
                       buf[4] <= '9' && buf[5] == '\0') {
                bcst_n = (buf[3] - '0') * 10 + (buf[4] - '0');
            }
            if (bcst_n == 0 || op->bcst) {
                diag_error_c_at("AS070", a->file, t->line, t->col,
                                "invalid or duplicate broadcast decorator "
                                "'{%s}'",
                                buf);
                return false;
            }
            op->bcst = bcst_n;
        } else if ((buf[0] == 'k' || buf[0] == 'K') && buf[1] >= '1' &&
                   buf[1] <= '7' && buf[2] == '\0') {
            if (seen_mask) {
                diag_error_c_at("AS071", a->file, t->line, t->col,
                                "duplicate mask decorator");
                return false;
            }
            seen_mask = true;
            op->mask = buf[1] - '0';
        } else if (strcasecmp(buf, "k0") == 0) {
            diag_error_c_at("AS072", a->file, t->line, t->col,
                            "'{k0}' is not a valid mask operand");
            return false;
        } else if (strcasecmp(buf, "rn-sae") == 0 ||
                   strcasecmp(buf, "rd-sae") == 0 ||
                   strcasecmp(buf, "ru-sae") == 0 ||
                   strcasecmp(buf, "rz-sae") == 0) {
            if (op->rc) {
                diag_error_c_at("AS073", a->file, t->line, t->col,
                                "duplicate rounding decorator");
                return false;
            }
            op->rc = (buf[1] == 'n' || buf[1] == 'N')   ? 1
                     : (buf[1] == 'd' || buf[1] == 'D') ? 2
                     : (buf[1] == 'u' || buf[1] == 'U') ? 3
                                                        : 4;
        } else if (strcasecmp(buf, "sae") == 0) {
            if (op->rc) {
                diag_error_c_at("AS073", a->file, t->line, t->col,
                                "duplicate rounding decorator");
                return false;
            }
            op->rc = 5;
        } else {
            diag_error_c_at("AS074", a->file, t->line, t->col,
                            "unknown decorator '{%s}'",
                            buf);
            return false;
        }
        i = j + 1;
    }
    if (seen_z && !seen_mask) {
        diag_error_c_at("AS075", a->file, v[*pi].line, v[*pi].col,
                        "'{z}' requires a mask '{k1}'..'{k7}'");
        return false;
    }
    op->zeroing = seen_z;
    *pi = i;
    return true;
}

/* ================================================================
 * 内存操作数编码分析
 * ================================================================ */

typedef struct {
    int      mod, rm;
    bool     has_sib;
    int      sib_scale, sib_index, sib_base;
    int      disp_len;
    uint64_t disp;
    bool     rex_x, rex_b;
    bool        has_reloc;    /* elf64：disp 含符号引用（绝对 disp32） */
    const char *reloc_name;   /* 目标符号名（借用表达式原文） */
    int         reloc_sec_idx; /* -1 或节下标（SECTION 符号） */
    const char *reloc_wrt;    /* `wrt ..gotpc` 修饰名（ADR-0090） */
} MemEnc;

/* 地址尺寸（bit）由操作数决定，模式只提供默认值（ADR-0023 D1）：
 * 有基址取基址宽度、无基址取变址宽度（VSIB 的向量变址不参与）、
 * 都没有则取模式默认（bits 16 → 16，bits 32 → 32，bits 64 → 64）。 */
static int mode_addr_bits(const Asm *a) {
    return a->bits == 16 ? 16 : (a->bits == 32 ? 32 : 64);
}

static int mem_addr_bits(const Asm *a, const Operand *m) {
    if (m->base) {
        return m->base->width * 8;
    }
    if (m->index && !m->vsib) {
        return m->index->width * 8;
    }
    return mode_addr_bits(a);
}

/* 地址尺寸前缀（0x67）的判据与 want_size_prefix 同构：地址尺寸不等于
 * 本模式的默认地址尺寸。注意两者默认值不同——操作数尺寸在 64 位模式
 * 默认 32，地址尺寸在 64 位模式默认 64，故 0x67 只由 32 位地址触发。 */
static bool want_addr_prefix(const Asm *a, int abits) {
    return abits != mode_addr_bits(a);
}

/* 解析 [base + index*scale + disp]，确定 ModRM/SIB 形态与位移长度。
 * 含符号引用的位移固定使用 32 位，保证两趟长度一致。 */
/* disp8_scale：disp8 的缩放系数（EVEX disp8×N 压缩元组；0 表示该形式
 * 不做压缩，传统/VEX 路径与无元组的 EVEX 行都传 0）。选择 disp8 时
 * 位移值必须能被 N 整除且商落在有符号 8 位。 */
static bool mem_analyze(Asm *a, const Operand *m, MemEnc *me,
                        int disp8_scale, RefAccess acc) {
    memset(me, 0, sizeof *me);
    bool pass2 = a->pass == 2;
    bool has_sym = m->disp && m->disp_has_symbol;
    /* ASM86 V2.0（ADR-0163）：第一趟就尝试求值符号位移，值已知且能压
     * 成 disp8 时按 disp8 布局，保证两趟长度一致。 */
    bool v2_sym_known = false;
    int64_t v = 0;

    if (m->disp) {
        if (lang_fmt_is_obj(a->format) && pass2 && has_sym) {
            int64_t     field = 0;
            bool        has_reloc = false;
            const char *name = NULL;
            int         sec_idx = -1;
            if (!eval_write(a, m->disp, &field, &has_reloc, &name,
                            &sec_idx, acc, m->rip_rel, &me->reloc_wrt)) {
                return false;
            }
            v = field;
            if (has_reloc) {
                me->has_reloc = true;
                me->reloc_name = name;
                me->reloc_sec_idx = sec_idx;
            }
        } else if (!has_sym || pass2) {
            if (!asm_eval(a, m->disp, &v, acc)) {
                return false;
            }
        } else if (a->compat_asm86 >= 2 && !lang_fmt_is_obj(a->format)) {
            /* V2.0：第一趟求值后向符号；前向符号求值失败则保留 disp16。 */
            int64_t probe = 0;
            if (asm_eval(a, m->disp, &probe, acc)) {
                v = probe;
                v2_sym_known = true;
            }
        }
    }

    me->rex_b = m->base && m->base->code >= 8;
    me->rex_x = m->index && m->index->code >= 8;

    int abits = mem_addr_bits(a, m);

    if (abits == 16) {
        /* 16 位寻址（SDM 表 2-2）：无 SIB、无比例，rm 由基址/变址的
         * 组合决定；[bp] 的 mod=00 被「disp16 绝对地址」占用，故必须
         * 编成 mod=01 + disp8=0。 */
        int b3 = m->base ? (m->base->code & 7) : -1;
        int i3 = m->index ? (m->index->code & 7) : -1;
        int rm;
        bool bp_based = false;

        if (b3 < 0 && i3 < 0) {
            rm = 6; /* [disp16] 绝对地址 */
        } else if (i3 < 0) {
            rm = b3 == 3 ? 7 : (b3 == 5 ? 6 : (b3 == 6 ? 4 : 5));
            bp_based = b3 == 5;
        } else if (b3 < 0) {
            rm = i3 == 6 ? 4 : 5;
        } else {
            int c0 = b3, c1 = i3;
            if (c0 > c1) {
                int t = c0;
                c0 = c1;
                c1 = t;
            }
            /* mod=00 的「被 disp16 占用」例外只针对 [bp] 单寄存器；
             * [bp+si]/[bp+di] 可以不带位移。 */
            rm = c0 == 3 ? (c1 == 6 ? 0 : 1) : (c1 == 6 ? 2 : 3);
        }
        me->rm = rm;
        me->has_sib = false;
        if (b3 < 0 && i3 < 0) {
            me->mod = 0;
            me->disp_len = 2;
            me->disp = (uint64_t)v;
            if (!me->has_reloc && (pass2 || !has_sym) &&
                !value_fits(v, 16, false)) {
                diag_error_c_at("AS076", a->file, m->line, m->col,
                                "address %" PRId64 " is not 16-bit", v);
                return false;
            }
            return true;
        }
        int dl;
        /* 含符号位移：仅 ASM86 V2.0 + bin 且值已知时才允许 disp8；
         * 其余情况（含 V1.0 与对象格式）仍固定 disp16（ADR-0163）。 */
        if (has_sym &&
            !(a->compat_asm86 >= 2 && !lang_fmt_is_obj(a->format) &&
              (pass2 || v2_sym_known))) {
            dl = 2;
        } else if (v == 0 && !bp_based) {
            dl = 0;
        } else if (value_fits(v, 8, true)) {
            dl = 1;
        } else {
            dl = 2;
        }
        if (dl == 2 && !me->has_reloc && (!has_sym || pass2) &&
            !disp_fits(v, 16)) {
            diag_error_c_at("AS077", a->file, m->line, m->col,
                            "displacement %" PRId64 " out of range for disp16",
                            v);
            return false;
        }
        me->disp_len = dl;
        me->mod = dl == 0 ? 0 : (dl == 1 ? 1 : 2);
        me->disp = (uint64_t)v;
        return true;
    }

    if (!m->base) {
        /* NASM 方言：无基址也无变址时用 `mod=00 rm=101 + disp32`（绝对
         * 地址，7 字节），不必绕 SIB——SIB 那套只为了表达变址或 64 位的
         * 「相对 disp32 占位」，白白长一个字节。长模式里 rm=101 是
         * RIP-relative，绝对地址仍要走 SIB。ADR-0074 D3 */
        if (a->nasm && a->bits != 64 && !m->index && !m->rip_rel) {
            me->mod = 0;
            me->rm = 5;
            me->has_sib = false;
            me->disp_len = 4;
            me->disp = (uint64_t)v;
            if (!me->has_reloc && (pass2 || !has_sym) &&
                !value_fits(v, 32, true)) {
                diag_error_c_at("AS078", a->file, m->line, m->col,
                                "address %" PRId64 " is not 32-bit", v);
                return false;
            }
            return true;
        }
        /* 无基址：SIB base=101 + disp32（绝对地址） */
        me->mod = 0;
        me->rm = 4;
        me->has_sib = true;
        me->sib_base = 5;
        me->sib_index = m->index ? (m->index->code & 7) : 4;
        me->sib_scale = m->scale ? m->scale : 1;
        me->disp_len = 4;
        me->disp = (uint64_t)v;
        if (!me->has_reloc && (pass2 || !has_sym)) {
            if (!value_fits(v, 32, true)) {
                diag_error_c_at("AS078", a->file, m->line, m->col,
                                "address %" PRId64 " is not 32-bit", v);
                return false;
            }
        }
        return true;
    }

    int b3 = m->base->code & 7;
    int dl;
    bool compress = disp8_scale > 0;
    int64_t q = compress ? v / disp8_scale : v;
    bool fits8 = compress
                     ? (v % disp8_scale == 0 && value_fits(q, 8, true))
                     : value_fits(v, 8, true);
    if (has_sym || m->addr_force32) {
        dl = 4;
    } else if (b3 == 5) {
        /* rbp/r13 的 mod=00 表示 RIP 相对，必须显式位移 */
        dl = fits8 ? 1 : 4;
    } else if (v == 0) {
        dl = 0;
    } else if (fits8) {
        dl = 1;
    } else {
        dl = 4;
    }

    if (dl == 1 && !fits8) {
        diag_error_c_at("AS079", a->file, m->line, m->col,
                        "displacement %" PRId64 " out of range for disp8", v);
        return false;
    }
    if (dl == 4 && !me->has_reloc && (!has_sym || pass2) &&
        !value_fits(v, 32, true)) {
        diag_error_c_at("AS080", a->file, m->line, m->col,
                        "displacement %" PRId64 " out of range for disp32", v);
        return false;
    }

    me->disp_len = dl;
    me->mod = dl == 0 ? 0 : (dl == 1 ? 1 : 2);
    me->has_sib = (m->index != NULL) || b3 == 4;
    if (me->has_sib) {
        me->rm = 4;
        me->sib_base = b3;
        me->sib_index = m->index ? (m->index->code & 7) : 4;
        me->sib_scale = m->scale ? m->scale : 1;
    } else {
        me->rm = b3;
    }
    /* disp8×N：写入的是压缩后的商（v 在 disp_len==4 时保持原值）。 */
    me->disp = (dl == 1 && compress) ? (uint64_t)q : (uint64_t)v;
    return true;
}

/* ================================================================
 * 基础编码工具
 * ================================================================ */

static void put8(SBuf *b, unsigned v) {
    sbuf_putc(b, (char)(v & 0xFF));
}

static void put_le(SBuf *b, uint64_t v, int n) {
    for (int i = 0; i < n; i++) {
        sbuf_putc(b, (char)((v >> (8 * i)) & 0xFF));
    }
}

static bool expect_nops(Asm *a, const char *mn, int got, int want, int line,
                        int col) {
    if (got == want) {
        return true;
    }
    diag_error_c_at("AS081", a->file, line, col,
                    "instruction '%s' expects %d operand%s, got %d", mn, want,
                    want == 1 ? "" : "s", got);
    return false;
}

/* 计算 REX 字节并判断是否需要写出。 */
static bool build_rex(Asm *a, bool w, int reg_field, const Operand *rmop,
                      const MemEnc *me, const Operand *ops, int nops, int line,
                      int col, int *rex_out, bool *need_out) {
    if (a->bits != 64) {
        /* 16/32 位模式都没有 REX。寄存器可用性（编号 ≥ 8 与 spl/dil 一类）
         * 已在 `emit_insn_form` 入口统一校验（ADR-0041）——本函数是唯一
         * 发射入口之下的编码器，不再重复判。 */
        *rex_out = 0;
        *need_out = false;
        return true;
    }

    bool r = reg_field >= 8;
    bool x = false, b = false;
    if (rmop && rmop->kind == OP_MEM && me) {
        x = me->rex_x;
        b = me->rex_b;
    }
    if (rmop && rmop->kind == OP_REG && rmop->reg->code >= 8) {
        b = true;
    }
    bool        need = w || r || x || b;
    bool        high8 = false;
    const char *high_name = NULL;

    for (int i = 0; i < nops; i++) {
        const Operand *op = &ops[i];
        if (op->kind != OP_REG) {
            continue;
        }
        if (op->reg->high8) {
            high8 = true;
            high_name = op->reg->name;
        }
        if (op->reg->force_rex) {
            need = true;
        }
        if (op->reg->code >= 8) {
            need = true;
        }
    }
    if (high8 && need) {
        diag_error_c_at("AS166", a->file, line, col,
                        "high-byte register '%s' cannot be used with a REX "
                        "prefix",
                        high_name ? high_name : "?");
        return false;
    }
    *rex_out = 0x40 | (w ? 8 : 0) | (r ? 4 : 0) | (x ? 2 : 0) | (b ? 1 : 0);
    *need_out = need;
    return true;
}

/* 该操作数宽度在本模式下是否需要 0x66（ADR-0020 D1）。
 *
 * 判据只有一句：宽度不等于本模式的默认操作数尺寸。默认尺寸是
 * 16（bits 16）或 32（bits 32/64），故 16 位模式下 32 位要发、64 位
 * 模式下 16 位要发；8 位与 REX.W 与这里无关。`bits 32` 尚未实现，
 * 但写成这个形式后 S5 落地时这一处不需要再改。
 *
 * 描述符类指令的 N66（「宽度 2 也不发 66」）不在这里表达，由调用方
 * 在判据之后单独排除（ADR-0018 已固定 8C/8E 两行的取值）。 */
static bool want_size_prefix(const Asm *a, int width) {
    if (width == 1 || width == 8) {
        return false;
    }
    return (a->bits == 16) ? (width == 4) : (width == 2);
}

/* 写出 ModRM/SIB/位移。me 为 NULL 表示操作数是寄存器或 RIP 相对。 */
static bool emit_modrm(Asm *a, SBuf *b, const Operand *rmop, int reg_field,
                       const MemEnc *me, int line, int col) {
    if (rmop->kind == OP_REG) {
        put8(b, 0xC0 | ((reg_field & 7) << 3) | (rmop->reg->code & 7));
        return true;
    }
    if (rmop->rip_rel) {
        put8(b, 0x05 | ((reg_field & 7) << 3));
        if (a->pass == 2) {
            /* 指令总长此时未知（尾随立即数、指令体外的 lock/rep 前缀
             * 都尚未写入），记录回填项，由 resolve_rip_fixes 在指令
             * 完整拼装后统一求值并写入 disp32。 */
            if (a->n_rip_fixes == a->cap_rip_fixes) {
                size_t  ncap = a->cap_rip_fixes ? a->cap_rip_fixes * 2 : 4;
                RipFix *nv =
                    (RipFix *)xrealloc(a->rip_fixes, ncap * sizeof *nv);
                a->rip_fixes = nv;
                a->cap_rip_fixes = ncap;
            }
            RipFix *fx = &a->rip_fixes[a->n_rip_fixes++];
            fx->expr = rmop->disp;
            ((Operand *)rmop)->disp = NULL; /* 所有权转移给回填项 */
            fx->off = b->len; /* disp32 在指令体内的起始偏移 */
            fx->line = rmop->line;
            fx->col = rmop->col;
            fx->acc = op_access(a, rmop);
        }
        put_le(b, 0, 4);
        return true;
    }
    put8(b, (me->mod << 6) | ((reg_field & 7) << 3) | (me->rm & 7));
    if (me->has_sib) {
        int ss = me->sib_scale == 1   ? 0
                 : me->sib_scale == 2 ? 1
                 : me->sib_scale == 4 ? 2
                                      : 3;
        put8(b, (ss << 6) | ((me->sib_index & 7) << 3) |
                    (me->sib_base & 7));
    }
    /* disp 字段在节内的起点：此刻 b 里还没有位移字节。 */
    uint32_t off = (uint32_t)(a->secs[a->cur].bytes.len + b->len);
    uint64_t dispv = me->disp;
    if (me->has_reloc && me->reloc_wrt) {
        /* `wrt` 的绝对位移（ADR-0090 D3、ADR-0092 D2–D6）：字段值与加数
         * 都先按公式改写，再写字节。 */
        uint32_t type   = 0;
        int64_t  addend = 0;
        int64_t  field  = (int64_t)me->disp;
        if (!wrt_field(a, me->reloc_wrt, false, me->disp_len, true, field, off,
                       &type, &field, &addend, line, col)) {
            return false;
        }
        dispv = (uint64_t)field;
        if (!reloc_add(a, a->cur, off, type, me->reloc_name,
                       me->reloc_sec_idx, addend, line, col)) {
            return false;
        }
    }
    put_le(b, dispv, me->disp_len);
    if (me->has_reloc && !me->reloc_wrt) {
        /* [abs sym]：disp32 绝对 → R_X86_64_32S，加数 = 字段值 */
        if (!reloc_add(a, a->cur, off, LANG_R_X86_64_32S, me->reloc_name,
                       me->reloc_sec_idx, (int64_t)me->disp, line, col)) {
            return false;
        }
    }
    return true;
}

/* 指令完整拼装后求值 RIP 相对位移并回填。b 为包含前缀与全部指令
 * 字节的最终缓冲，pfx_len 为指令体外的前缀字节数（lock/rep）。 */
static bool resolve_rip_fixes(Asm *a, SBuf *b, int pfx_len) {
    for (size_t i = 0; i < a->n_rip_fixes; i++) {
        RipFix *fx = &a->rip_fixes[i];
        int64_t disp;
        uint32_t off = (uint32_t)(a->secs[a->cur].bytes.len +
                                  (size_t)pfx_len + fx->off);
        if (lang_fmt_is_obj(a->format) && expr_has_symbol(a, fx->expr)) {
            int64_t     field = 0;
            bool        has_reloc = false;
            const char *name = NULL;
            const char *wrt = NULL;
            int         sec_idx = -1;
            if (!eval_write(a, fx->expr, &field, &has_reloc, &name,
                            &sec_idx, fx->acc, true, &wrt)) {
                return false;
            }
            if (has_reloc && wrt) {
                /* PC 相对形态（ADR-0090 D3、ADR-0092 D3–D4）：rip-relative
                 * 内存与 `call`/`jmp` 共用一套口径，加数 = 字段值 − 4。 */
                uint32_t type   = 0;
                int64_t  addend = 0;
                if (!wrt_field(a, wrt, true, 4, false, field, 0, &type, &field,
                               &addend, fx->line, fx->col)) {
                    return false;
                }
                if (!reloc_add(a, a->cur, off, type, name, sec_idx, addend,
                               fx->line, fx->col)) {
                    return false;
                }
                disp = field;
            } else if (has_reloc) {
                /* 字段写用户位移；加数 = 字段值 − 4。 */
                if (!reloc_add(a, a->cur, off, LANG_R_X86_64_PC32, name,
                               sec_idx, field - 4, fx->line, fx->col)) {
                    return false;
                }
                disp = field;
            } else {
                /* 纯常量 / 同节差消解：与旧路径一致按位移写出。 */
                uint64_t insn_addr = a->org_base +
                                     a->secs[a->cur].file_off +
                                     a->secs[a->cur].bytes.len;
                int64_t next = (int64_t)insn_addr + (int64_t)b->len;
                disp = field - next;
                if (!value_fits(disp, 32, true)) {
                    diag_error_c_at("AS167", a->file, fx->line, fx->col,
                                    "RIP-relative displacement out of range");
                    return false;
                }
            }
        } else {
            int64_t target;
            if (!asm_eval(a, fx->expr, &target, fx->acc)) {
                return false;
            }
            uint64_t insn_addr = a->org_base + a->secs[a->cur].file_off +
                                 a->secs[a->cur].bytes.len;
            int64_t next = (int64_t)insn_addr + (int64_t)b->len;
            disp = target - next;
            if (!value_fits(disp, 32, true)) {
                diag_error_c_at("AS167", a->file, fx->line, fx->col,
                                "RIP-relative displacement out of range");
                return false;
            }
        }
        size_t off2 = (size_t)pfx_len + fx->off;
        for (int k = 0; k < 4; k++) {
            b->data[off2 + (size_t)k] =
                (char)(((uint32_t)disp >> (8 * k)) & 0xFF);
        }
    }
    /* 已回填完毕，释放表达式并复位，避免下一条语句重复处理。 */
    for (size_t i = 0; i < a->n_rip_fixes; i++) {
        lang_expr_free(a->rip_fixes[i].expr);
    }
    a->n_rip_fixes = 0;
    return true;
}

/* ================================================================
 * cpu 能力设置
 * ================================================================ */

/* 把该语句剩余记号拼接并转小写；点为语句位置后的全部记号，允许
 * sse4.1、skylake-avx512 这类带标点的写法。 */
static bool cpu_name_from_stmt(const LangIrStmt *s, size_t body, char *buf,
                               size_t cap) {
    size_t k = 0;

    for (size_t i = body; i < s->n; i++) {
        const char *t = s->v[i].text;
        for (size_t j = 0; t[j]; j++) {
            if (k + 1 >= cap) {
                return false;
            }
            buf[k++] = cpu_fold(t[j]);
        }
    }
    buf[k] = '\0';
    return k > 0;
}

/* 检查指令所需扩展是否被当前 cpu 允许；未限制时一律通过。 */
/* 能力是否满足；不产生诊断。供形式匹配试错用（见 enc_insn_db）。 */
static bool cpu_has(const Asm *a, CpuFeat feat) {
    return cpu_feat_is_zero(feat) || !a->cpu_restricted ||
           cpu_feat_contains(a->cpu_feat, feat);
}

/* 该宽度的操作数是否需要 80386（ADR-0020 D2）。`0x66` 在 8086/286 上
 * 根本不是前缀，静默发出去就是错码，所以「宽度 4 + 16 位模式」必须
 * 单独门控。判据挂宽度而不是挂数据行：gprW 一行覆盖 16/32/64 三种宽度，
 * 逐行标 feature 表达不出来（与 ADR-0017 的寄存器级门控同一思路）。
 * 数据表路径（emit_gpr_form）与两条手写路径（in/out、描述符类）共用。 */
static bool width_needs_i386(const Asm *a, int width) {
    return a->bits == 16 && width == 4 && !cpu_has(a, CPU_FEAT_I386);
}

static bool cpu_allows(const Asm *a, CpuFeat feat, const char *mn, int line,
                       int col) {
    char feat_name[192];

    if (cpu_has(a, feat)) {
        return true;
    }
    /* 0F 双字节操作码空间自 80286 引入。8086/80186 上不是「缺某个扩展」，
     * 而是整个操作码空间都不存在（SDM Vol.2 的 one-byte/two-byte 分界），
     * 所以用专门文案说清原因，而不是报一个用户没听过的扩展名。 */
    if (cpu_feat_eq(feat, CPU_FEAT_I286)) {
        diag_error_c_at("AS082", a->file, line, col,
                        "instruction '%s' requires 80286 or later "
                        "(0F-prefixed opcodes do not exist on the 8086)",
                        mn);
        return false;
    }
    diag_error_c_at("AS083", a->file, line, col,
                    "instruction '%s' requires %s, which is not enabled by cpu "
                    "'%s'",
                    mn, cpu_feat_name(feat, feat_name, sizeof feat_name),
                    a->cpu_name);
    return false;
}

/* 寄存器的最低 CPU 层级（regs.dat 第 5 列，目前只有 fs/gs = i386）。
 * 与 cpu_allows 分开：这条不是「指令要什么扩展」，而是「寄存器本身
 * 这一代 CPU 上不存在」，所以文案说的是寄存器名而不是助记符。 */
static bool reg_cpu_allows(const Asm *a, const RegDef *r, int line, int col) {
    if (!r || cpu_feat_is_zero(r->cpu) || cpu_has(a, r->cpu)) {
        return true;
    }
    /* i386 沿用 TC-017 冻结的文案（fs/gs 的断言依赖它）；其余层级
     * （如 cr8 的 x86-64）按能力显示名报，不能都说成 80386。 */
    if (cpu_feat_eq(r->cpu, CPU_FEAT_I386)) {
        diag_error_c_at("AS084", a->file, line, col,
                        "register '%s' requires 80386 or later", r->name);
    } else {
        char feat_name[192];
        diag_error_c_at("AS085", a->file, line, col,
                        "register '%s' requires %s, which is not enabled by "
                        "cpu '%s'",
                        r->name,
                        cpu_feat_name(r->cpu, feat_name, sizeof feat_name),
                        a->cpu_name);
    }
    return false;
}

/* bits 16|64：设置代码位宽，不产生字节。默认 64。
 * 16 位模式把默认操作数大小改为 16、内存操作数按 16 位组合寄存器编码、
 * 近分支使用 rel16；32 位输出尚未实现，报错而不是静默按 64 位处理。 */
static bool asm_bits(Asm *a, const LangIrStmt *s, size_t body) {
    if (body == s->n) {
        diag_error_c_at("AS086", a->file, s->line, s->col,
                        "bits requires a value (16 or 64)");
        return false;
    }
    const LangTok *t = &s->v[body];
    int64_t        v = 0;

    if (body + 1 != s->n) {
        diag_error_c_at("AS087", a->file, s->v[body + 1].line, s->v[body + 1].col,
                        "bits takes exactly one value");
        return false;
    }
    if (t->kind != LANG_TOK_NUMBER || !lang_parse_int(t->text, &v)) {
        diag_error_c_at("AS088", a->file, t->line, t->col,
                        "bits requires a numeric value (16, 32 or 64)");
        return false;
    }
    if (v != 16 && v != 32 && v != 64) {
        diag_error_c_at("AS089", a->file, t->line, t->col,
                        "unsupported bit width %" PRId64 " (use 16, 32 or 64)",
                        v);
        return false;
    }
    /* 32 位与 16 位一样只有 flat binary：没有 ELF32 输出格式
     * （ADR-0024 D1，ELF32 是独立的输出格式工作）。win64 是 COFF AMD64，
     * 只有一种位宽（ADR-0045 D2）。 */
    if (v != 64 && a->format == LANG_FMT_ELF64) {
        diag_error_c_at("AS090", a->file, t->line, t->col,
                        "bits %" PRId64 " requires flat binary output", v);
        return false;
    }
    if (v != 64 && (a->format == LANG_FMT_WIN64 ||
                    a->format == LANG_FMT_MACHO64)) {
        diag_error_c_at("AS091", a->file, t->line, t->col,
                        "format '%s' requires bits 64", lang_fmt_name(a->format));
        return false;
    }
    if (v != 32 && lang_fmt_is_obj32(a->format)) {
        diag_error_c_at("AS092", a->file, t->line, t->col,
                        "format '%s' requires bits 32", lang_fmt_name(a->format));
        return false;
    }
    a->bits = (int)v;
    return true;
}

/* NASM `default rel|abs`（ADR-0083）：只改裸 `[符号_expr]` 的默认寻址，
 * 不产生字节。多个参数按 NASM 的记号流口径依次应用，最后一个生效；
 * 逗号只是分隔符。fs/gs/bnd/nobnd 等本卡不支持，明确报错。 */
static bool asm_default(Asm *a, const LangIrStmt *s, size_t body) {
    int  mode = a->default_mode;
    bool seen = false;
    for (size_t i = body; i < s->n; i++) {
        const LangTok *t = &s->v[i];
        if (is_punct(t, ",")) {
            continue;
        }
        if (t->kind == LANG_TOK_IDENT && strcasecmp(t->text, "rel") == 0) {
            mode = 1;
            seen = true;
            continue;
        }
        if (t->kind == LANG_TOK_IDENT && strcasecmp(t->text, "abs") == 0) {
            mode = 0;
            seen = true;
            continue;
        }
        diag_error_c_at("AS249", a->file, t->line, t->col,
                        "invalid parameter to 'default' directive "
                        "(expected rel or abs)");
        return false;
    }
    if (!seen) {
        diag_error_c_at("AS249", a->file, s->line, s->col,
                        "invalid parameter to 'default' directive "
                        "(expected rel or abs)");
        return false;
    }
    a->default_mode = mode;
    return true;
}

static bool asm_cpu(Asm *a, const LangIrStmt *s, size_t body) {
    char name[64];

    if (!cpu_name_from_stmt(s, body, name, sizeof name)) {
        diag_error_c_at("AS093", a->file, s->line, s->col, "cpu requires a name");
        return false;
    }
    if (cpu_name_eq(name, "all")) {
        a->cpu_restricted = false;
        a->cpu_feat = cpu_feat_zero();
        a->cpu_name = "all";
        return true;
    }
    const CpuDef *d = cpu_lookup(name);
    if (!d) {
        d = cpu_isa_lookup(name);
    }
    if (!d) {
        diag_error_c_at("AS094", a->file, s->line, s->col,
                        "unknown cpu name '%s'",
                        name);
        return false;
    }
    if (d->max_bits < (unsigned)a->bits) {
        diag_error_c_at("AS095", a->file, s->line, s->col,
                        "cpu '%s' cannot execute %d-bit code", d->name, a->bits);
        return false;
    }
    a->cpu_restricted = true;
    a->cpu_feat = d->feat;
    a->cpu_name = d->name;
    return true;
}

/* ================================================================
 * 指令编码
 * ================================================================ */

/* 直接跳转/调用：记录第一趟布局，第二趟回填位移。 */

/* ================================================================
 * 字符串指令与串前缀
 * ================================================================ */

/* cond 表示该指令与 repe/repne（F3/F2）搭配，否则只与 rep（F3）搭配。
 * movsd/cmpsd 与 SSE 指令同名：仅无操作数形式按字符串指令处理。 */
typedef struct {
    const char   *mn;
    int           width;
    unsigned char opc;
    bool          cond;
} StrInsnDef;

static const StrInsnDef STR_INSNS[] = {
    {"movsb", 1, 0xA4, false}, {"movsw", 2, 0xA5, false},
    {"movsd", 4, 0xA5, false}, {"movsq", 8, 0xA5, false},
    {"stosb", 1, 0xAA, false}, {"stosw", 2, 0xAB, false},
    {"stosd", 4, 0xAB, false}, {"stosq", 8, 0xAB, false},
    {"lodsb", 1, 0xAC, false}, {"lodsw", 2, 0xAD, false},
    {"lodsd", 4, 0xAD, false}, {"lodsq", 8, 0xAD, false},
    {"cmpsb", 1, 0xA6, true},  {"cmpsw", 2, 0xA7, true},
    {"cmpsd", 4, 0xA7, true},  {"cmpsq", 8, 0xA7, true},
    {"scasb", 1, 0xAE, true},  {"scasw", 2, 0xAF, true},
    {"scasd", 4, 0xAF, true},  {"scasq", 8, 0xAF, true},
};

static const StrInsnDef *string_lookup(const char *mn) {
    for (size_t i = 0; i < sizeof STR_INSNS / sizeof STR_INSNS[0]; i++) {
        if (strcasecmp(STR_INSNS[i].mn, mn) == 0) {
            return &STR_INSNS[i];
        }
    }
    return NULL;
}

/* TC-166 / ADR-0118：SSE/VEX 谓词比较别名。名字形状是
 * `[v]cmp<token><type>`，imm8 取 SDM 的谓词编号（EQ_OQ=0 … TRUE_US=31）。
 * 短名是规范名的别名（eq≡EQ_OQ、lt≡LT_OS…）。传统 SSE 的立即数只有
 * 0–7，故只认 8 个短名；VEX 形式除 `EQ_OQ` 外 NASM 3.02 全部接受
 * （`vcmpeq_oq*` 的 VEX 写法 NASM 自己就拒绝）。编码与 CPU 门控原样
 * 复用基础指令，不在 insns.dat 增加隐含立即数规格。 */
#define CMP_TOK_LEGACY 0x1u
#define CMP_TOK_VEX    0x2u
/* 只接受 k 目标（EVEX）形式：NASM 3.02 拒绝 `eq_oq` 的 VEX 形式，只接受
 * `vcmpeq_oqps k1, xmm0, xmm1` 这类掩码目的写法（ADR-0191 D1）。 */
#define CMP_TOK_KONLY  0x4u

typedef struct {
    const char *tok;
    int         imm;
    unsigned    flags;
} CmpPredToken;

static const CmpPredToken CMP_PRED_TOKENS[] = {
    /* 传统 SSE 可用的 8 个短名（imm 0–7）。 */
    {"eq", 0, CMP_TOK_LEGACY | CMP_TOK_VEX},
    {"lt", 1, CMP_TOK_LEGACY | CMP_TOK_VEX},
    {"le", 2, CMP_TOK_LEGACY | CMP_TOK_VEX},
    {"unord", 3, CMP_TOK_LEGACY | CMP_TOK_VEX},
    {"neq", 4, CMP_TOK_LEGACY | CMP_TOK_VEX},
    {"nlt", 5, CMP_TOK_LEGACY | CMP_TOK_VEX},
    {"nle", 6, CMP_TOK_LEGACY | CMP_TOK_VEX},
    {"ord", 7, CMP_TOK_LEGACY | CMP_TOK_VEX},
    /* 其余短名只在 VEX 形式成立。 */
    {"false", 11, CMP_TOK_VEX},
    {"true", 15, CMP_TOK_VEX},
    {"ge", 13, CMP_TOK_VEX},
    {"gt", 14, CMP_TOK_VEX},
    {"nge", 9, CMP_TOK_VEX},
    {"ngt", 10, CMP_TOK_VEX},
    /* 32 个规范名。`eq_oq` 的 VEX 形式 NASM 3.02 本身拒绝，只接受 k 目标
     * （EVEX）写法，故单独标 CMP_TOK_KONLY（ADR-0191）。 */
    {"eq_oq", 0, CMP_TOK_VEX | CMP_TOK_KONLY},
    {"lt_os", 1, CMP_TOK_VEX},
    {"le_os", 2, CMP_TOK_VEX},
    {"unord_q", 3, CMP_TOK_VEX},
    {"neq_uq", 4, CMP_TOK_VEX},
    {"nlt_us", 5, CMP_TOK_VEX},
    {"nle_us", 6, CMP_TOK_VEX},
    {"ord_q", 7, CMP_TOK_VEX},
    {"eq_uq", 8, CMP_TOK_VEX},
    {"nge_us", 9, CMP_TOK_VEX},
    {"ngt_us", 10, CMP_TOK_VEX},
    {"false_oq", 11, CMP_TOK_VEX},
    {"neq_oq", 12, CMP_TOK_VEX},
    {"ge_os", 13, CMP_TOK_VEX},
    {"gt_os", 14, CMP_TOK_VEX},
    {"true_uq", 15, CMP_TOK_VEX},
    {"eq_os", 16, CMP_TOK_VEX},
    {"lt_oq", 17, CMP_TOK_VEX},
    {"le_oq", 18, CMP_TOK_VEX},
    {"unord_s", 19, CMP_TOK_VEX},
    {"neq_us", 20, CMP_TOK_VEX},
    {"nlt_uq", 21, CMP_TOK_VEX},
    {"nle_uq", 22, CMP_TOK_VEX},
    {"ord_s", 23, CMP_TOK_VEX},
    {"eq_us", 24, CMP_TOK_VEX},
    {"nge_uq", 25, CMP_TOK_VEX},
    {"ngt_uq", 26, CMP_TOK_VEX},
    {"false_os", 27, CMP_TOK_VEX},
    {"neq_os", 28, CMP_TOK_VEX},
    {"ge_oq", 29, CMP_TOK_VEX},
    {"gt_oq", 30, CMP_TOK_VEX},
    {"true_us", 31, CMP_TOK_VEX},
};

static const char *const CMP_BASE_NAMES[4] = {"cmpps", "cmppd", "cmpss", "cmpsd"};
static const char *const VCMP_BASE_NAMES[4] = {"vcmpps", "vcmppd", "vcmpss",
                                               "vcmpsd"};
static const char *const CMP_TYPE_NAMES[4] = {"ps", "pd", "ss", "sd"};
static const char *const CMP_IMM_TEXT[32] = {
    "0",  "1",  "2",  "3",  "4",  "5",  "6",  "7",  "8",  "9",  "10",
    "11", "12", "13", "14", "15", "16", "17", "18", "19", "20", "21",
    "22", "23", "24", "25", "26", "27", "28", "29", "30", "31"};

typedef struct {
    const char *base;   /* 基础助记符，如 "vcmpps" */
    const char *imm;    /* 静态 imm8 十进制串 */
    bool        vex;    /* VEX 族：3 操作数，也接受省略中位的 2 操作数 */
    bool        k_only; /* 只接受 k 目标（EVEX）形式（ADR-0191） */
} InsnAlias;

static char ascii_lower(char c) {
    return (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
}

static bool ci_prefix(const char *s, const char *prefix) {
    while (*prefix) {
        if (ascii_lower(*s) != ascii_lower(*prefix)) {
            return false;
        }
        s++;
        prefix++;
    }
    return true;
}

static bool ci_equal_n(const char *a, const char *b, size_t n) {
    for (size_t i = 0; i < n; i++) {
        if (ascii_lower(a[i]) != ascii_lower(b[i])) {
            return false;
        }
    }
    return true;
}

/* 解析 `[v]cmp<token><type>`；成功时填 out 并返回 true。 */
static bool cmp_alias_parse(const char *mn, InsnAlias *out) {
    if (mn == NULL || mn[0] == '\0') {
        return false;
    }
    bool        vex = false;
    const char *p = mn;
    if (ci_prefix(p, "vcmp")) {
        vex = true;
        p += 4;
    } else if (ci_prefix(p, "cmp")) {
        p += 3;
    } else {
        return false;
    }

    size_t len = strlen(p);
    if (len < 3) { /* 至少一个字符的 token + 两字符类型；空 token 是基础指令 */
        return false;
    }
    const char *tok = p;
    size_t      tok_len = len - 2;
    const char *typ = p + tok_len;

    int type_idx = -1;
    for (int i = 0; i < 4; i++) {
        if (ci_prefix(typ, CMP_TYPE_NAMES[i]) && typ[2] == '\0') {
            type_idx = i;
            break;
        }
    }
    if (type_idx < 0) {
        return false;
    }

    unsigned want = vex ? CMP_TOK_VEX : CMP_TOK_LEGACY;
    for (size_t i = 0; i < sizeof CMP_PRED_TOKENS / sizeof CMP_PRED_TOKENS[0];
         i++) {
        const CmpPredToken *t = &CMP_PRED_TOKENS[i];
        if (!(t->flags & want)) {
            continue;
        }
        if (strlen(t->tok) == tok_len && ci_equal_n(t->tok, tok, tok_len)) {
            out->base = vex ? VCMP_BASE_NAMES[type_idx] : CMP_BASE_NAMES[type_idx];
            out->imm = CMP_IMM_TEXT[t->imm];
            out->vex = vex;
            out->k_only = (t->flags & CMP_TOK_KONLY) != 0;
            return true;
        }
    }
    return false;
}

/* PCLMULQDQ 的等价别名（ADR-0121）：SDM 把它们定义成基础指令加一个
 * 固定 imm8——首段 `lq`/`hq` 选 bit0、次段选 bit4，因此
 * `lqlq`=00h、`hqlq`=01h、`lqhq`=10h、`hqhq`=11h。名字形状固定、
 * 没有类型后缀，用 8 项静态表登记比前缀解析更直白。 */
typedef struct {
    const char *mn;   /* 别名原文，如 "pclmulhqhqdq" */
    const char *base; /* 基础助记符 */
    const char *imm;  /* 固定 imm8 十进制串 */
    bool        vex;
} PclmulAlias;

static const PclmulAlias PCLMUL_ALIASES[] = {
    {"pclmullqlqdq", "pclmulqdq", "0", false},
    {"pclmulhqlqdq", "pclmulqdq", "1", false},
    {"pclmullqhqdq", "pclmulqdq", "16", false},
    {"pclmulhqhqdq", "pclmulqdq", "17", false},
    {"vpclmullqlqdq", "vpclmulqdq", "0", true},
    {"vpclmulhqlqdq", "vpclmulqdq", "1", true},
    {"vpclmullqhqdq", "vpclmulqdq", "16", true},
    {"vpclmulhqhqdq", "vpclmulqdq", "17", true},
};

/* 命中 `[v]pclmul{lq,hq}{lq,hq}dq` 时填 out 并返回 true。 */
static bool pclmul_alias_parse(const char *mn, InsnAlias *out) {
    if (mn == NULL || mn[0] == '\0') {
        return false;
    }
    for (size_t i = 0; i < sizeof PCLMUL_ALIASES / sizeof PCLMUL_ALIASES[0];
         i++) {
        const PclmulAlias *t = &PCLMUL_ALIASES[i];
        if (strcasecmp(mn, t->mn) == 0) {
            out->base = t->base;
            out->imm = t->imm;
            out->vex = t->vex;
            out->k_only = false;
            return true;
        }
    }
    return false;
}

/* TC-227 / ADR-0167：NASM 的两类源码层别名。
 *   宽度固定：movsxb/movsxw/movzxb/movzxw —— 改写为基础指令，并把**源**
 *             操作数固定为 8/16 位（内存源可省略宽度词，等价 `byte`/`word`）。
 *   纯改名：  salx→shlx、vbcstnebf16ps→vbcstnebf162ps —— 操作数与字节全同。
 * 与 cmp/pclmul 别名一样只在源码层接受，反汇编仍输出基础助记符。 */
typedef struct {
    const char *alias;
    const char *base;
    int         src_w; /* 0=纯改名；1/2=固定源操作数宽度（字节） */
} RenameAlias;

static const RenameAlias RENAME_ALIASES[] = {
    {"movsxb", "movsx", 1},
    {"movsxw", "movsx", 2},
    {"movzxb", "movzx", 1},
    {"movzxw", "movzx", 2},
    {"salx", "shlx", 0},
    {"vbcstnebf16ps", "vbcstnebf162ps", 0},
};

static const RenameAlias *rename_alias_lookup(const char *mn) {
    if (mn == NULL || mn[0] == '\0') {
        return NULL;
    }
    for (size_t i = 0; i < sizeof RENAME_ALIASES / sizeof RENAME_ALIASES[0];
         i++) {
        if (strcasecmp(mn, RENAME_ALIASES[i].alias) == 0) {
            return &RENAME_ALIASES[i];
        }
    }
    return NULL;
}

/* APX SCC 条件后缀（ADR-0196）：ccmp/ctest 的助记符把条件码写在
 * 后缀里，SCC 值按 NASM `x86/insns.pl` 的 scc 表。`p/np/pe/po` 不在
 * SCC 集合内；t/f 分别占 0xA/0xB（与 Jcc 的 p/np 不同）。裸名等同 f。 */
typedef struct {
    const char *suf;
    int         scc;
} SccSuffix;

static const SccSuffix SCC_SUFFIXES[] = {
    {"o", 0},   {"no", 1},
    {"b", 2},   {"c", 2},   {"nae", 2},
    {"ae", 3},  {"nb", 3},  {"nc", 3},
    {"e", 4},   {"z", 4},
    {"ne", 5},  {"nz", 5},
    {"be", 6},  {"na", 6},
    {"a", 7},   {"nbe", 7},
    {"s", 8},   {"ns", 9},
    {"t", 10},  {"f", 11},
    {"l", 12},  {"nge", 12},
    {"ge", 13}, {"nl", 13},
    {"le", 14}, {"ng", 14},
    {"g", 15},  {"nle", 15},
};

/* 返回 SCC 值 0..15；不是 ccmp/ctest 或后缀非法时返回 -1。 */
static int ccmp_alias_scc(const char *mn) {
    if (mn == NULL) {
        return -1;
    }
    size_t base;
    if (ci_prefix(mn, "ccmp")) {
        base = 4;
    } else if (ci_prefix(mn, "ctest")) {
        base = 5;
    } else {
        return -1;
    }
    const char *suf = mn + base;
    if (*suf == '\0') {
        return 11; /* 裸 ccmp/ctest == f */
    }
    for (size_t i = 0; i < sizeof SCC_SUFFIXES / sizeof SCC_SUFFIXES[0];
         i++) {
        if (strcasecmp(suf, SCC_SUFFIXES[i].suf) == 0) {
            return SCC_SUFFIXES[i].scc;
        }
    }
    return -1;
}

static const char *ccmp_base_mnemonic(const char *mn) {
    return ci_prefix(mn, "ctest") ? "ctest" : "ccmp";
}

/* 只读名字判定（ADR-0103 D6）：显示层（配色分类器）复用这里的表，
 * 不再维护第二份寄存器/助记符名单。两个查找都忽略大小写，与汇编器
 * 的接受口径一致；不检查 CPU 能力，也不产生诊断。 */
bool lang_is_register(const char *name) {
    return name != NULL && name[0] != '\0' && reg_lookup(name) != NULL;
}

bool lang_is_mnemonic(const char *name) {
    if (name == NULL || name[0] == '\0') {
        return false;
    }
    InsnAlias alias;
    return insn_db_lookup(name) != NULL || string_lookup(name) != NULL ||
           cmp_alias_parse(name, &alias) || pclmul_alias_parse(name, &alias) ||
           rename_alias_lookup(name) != NULL || ccmp_alias_scc(name) >= 0;
}

static bool enc_string(Asm *a, OperandList *ol, const StrInsnDef *d, SBuf *b,
                       int line, int col) {
    if (!expect_nops(a, d->mn, ol->n, 0, line, col)) {
        return false;
    }
    /* 操作数大小前缀随模式：默认 16 位时 movsw 无需前缀、movsd 需要
     * 0x66；默认 32/64 位时相反。movsq 在 16 位模式不存在。 */
    if (d->width == 2) {
        if (a->bits != 16) {
            put8(b, 0x66);
        }
    } else if (d->width == 4) {
        if (a->bits == 16) {
            put8(b, 0x66);
        }
    } else if (d->width == 8) {
        if (a->bits != 64) {
            diag_error_c_at("AS168", a->file, line, col,
                            "64-bit string instruction '%s' is not available "
                            "in %d-bit mode",
                            d->mn, a->bits);
            return false;
        }
        put8(b, 0x48);
    }
    put8(b, d->opc);
    return true;
}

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

/* repz/repnz 是 repe/repne 的 MASM 写法（8086 手册即用 repz/repnz），
 * 与后者同字节（F3/F2）。诊断文案仍用规范名 repe/repne。
 * 段寄存器名走 regs.dat（es/cs/ss/ds/fs/gs 的编码域 0..5），避免与寄存器表
 * 出现第二份名单。fs/gs 是 386 起才有的（ADR-0017），能力检查在调用点。 */
static bool prefix_kind(const char *mn, PrefixKind *out) {
    if (strcasecmp(mn, "rep") == 0) {
        *out = PFX_REP;
    } else if (strcasecmp(mn, "repe") == 0 ||
               strcasecmp(mn, "repz") == 0) {
        *out = PFX_REPE;
    } else if (strcasecmp(mn, "repne") == 0 ||
               strcasecmp(mn, "repnz") == 0) {
        *out = PFX_REPNE;
    } else if (strcasecmp(mn, "lock") == 0) {
        *out = PFX_LOCK;
    } else {
        const RegDef *sr = reg_lookup(mn);
        if (!sr || !sr->sreg) {
            return false;
        }
        switch (sr->code) {
        case 0:
            *out = PFX_ES;
            break;
        case 1:
            *out = PFX_CS;
            break;
        case 2:
            *out = PFX_SS;
            break;
        case 3:
            *out = PFX_DS;
            break;
        case 4:
            *out = PFX_FS;
            break;
        case 5:
            *out = PFX_GS;
            break;
        default:
            /* regs.dat 只有 0..5 六个段寄存器；多出来的是数据错误。 */
            return false;
        }
    }
    return true;
}

static bool is_seg_prefix(PrefixKind pfx) {
    return pfx >= PFX_ES;
}

/* 必须穷举：原先的 `default: return "lock"` 会把段前缀在诊断里叫成 lock。 */
static const char *prefix_name(PrefixKind pfx) {
    switch (pfx) {
    case PFX_REP:
        return "rep";
    case PFX_REPE:
        return "repe";
    case PFX_REPNE:
        return "repne";
    case PFX_LOCK:
        return "lock";
    case PFX_ES:
        return "es";
    case PFX_CS:
        return "cs";
    case PFX_SS:
        return "ss";
    case PFX_DS:
        return "ds";
    case PFX_FS:
        return "fs";
    case PFX_GS:
        return "gs";
    default:
        return "prefix";
    }
}

/* 段前缀可作用的指令：内存操作数由指令**隐含**，源码里没有方括号可挂
 * `es:[...]`（ADR-0013 §2(2)）。
 *   xlat / xlatb      AL ← DS:[BX+AL]
 *   lods*             AL/AX/EAX/RAX ← DS:[SI]
 *   movs 与 cmps      源操作数 DS:[SI]（目的是 ES:[DI]，不可超越）
 */
static bool seg_overridable(const char *mn) {
    static const char *const ALLOWED[] = {
        "xlat",  "xlatb", "lodsb", "lodsw", "lodsd", "lodsq",
        "movsb", "movsw", "movsd", "movsq", "cmpsb", "cmpsw",
        "cmpsd", "cmpsq",
    };

    for (size_t i = 0; i < sizeof ALLOWED / sizeof ALLOWED[0]; i++) {
        if (strcasecmp(ALLOWED[i], mn) == 0) {
            return true;
        }
    }
    return false;
}

/* 有隐含内存访问但段**不可超越**的指令：stos/scas 的唯一访问是
 * ES:[DI]，而 ES 段不能改（SDM Vol.1 3.7.1.1）。前缀会被硬件忽略，
 * 所以拒绝而不是静默编出 `2E AA`（ADR-0013 §2(3)）。 */
static bool seg_fixed_es(const char *mn) {
    static const char *const FIXED[] = {
        "stosb", "stosw", "stosd", "stosq",
        "scasb", "scasw", "scasd", "scasq",
    };

    for (size_t i = 0; i < sizeof FIXED / sizeof FIXED[0]; i++) {
        if (strcasecmp(FIXED[i], mn) == 0) {
            return true;
        }
    }
    return false;
}

/* lock 允许的指令集合。 */
static bool lock_allowed_mnemonic(const char *mn) {
    static const char *const ALLOWED[] = {
        "add",  "adc",  "and",        "btc",        "btr",
        "bts",  "cmpxchg", "cmpxchg8b", "cmpxchg16b", "dec",
        "inc",  "neg",  "not",        "or",         "sbb",
        "sub",  "xadd", "xchg",       "xor",
    };

    for (size_t i = 0; i < sizeof ALLOWED / sizeof ALLOWED[0]; i++) {
        if (strcasecmp(ALLOWED[i], mn) == 0) {
            return true;
        }
    }
    return false;
}

/* 前缀与指令组合的合法性检查。operands 已完成解析。 */
static bool validate_prefix(Asm *a, PrefixKind pfx, const LangTok *mn,
                            const OperandList *ol, int line, int col) {
    if (pfx == PFX_LOCK) {
        if (!lock_allowed_mnemonic(mn->text)) {
            diag_error_c_at("AS169", a->file, line, col,
                            "instruction '%s' cannot be used with 'lock'",
                            mn->text);
            return false;
        }
        if (ol->n < 1 || ol->ops[0].kind != OP_MEM) {
            diag_error_c_at("AS170", a->file, line, col,
                            "'lock' requires a memory destination operand");
            return false;
        }
        return true;
    }

    /* 段前缀：只服务隐含内存访问的指令（ADR-0013）。有显式操作数的写法
     * 仍要求把段写在方括号外（ADR-0009 §2(1)），避免同一件事两种拼法。
     * 长模式的段寄存器不再有「默认段」语义（除 fs/gs），故只在 16/32 位
     * 模式可用（ADR-0024 D5）。 */
    if (is_seg_prefix(pfx)) {
        if (a->bits == 64) {
            diag_error_c_at("AS171", a->file, line, col,
                            "segment prefix '%s' is only available in 16- and "
                            "32-bit modes",
                            prefix_name(pfx));
            return false;
        }
        if (seg_fixed_es(mn->text)) {
            diag_error_c_at("AS172", a->file, line, col,
                            "the ES segment of '%s' cannot be overridden: its "
                            "only memory access is ES:[DI]",
                            mn->text);
            return false;
        }
        if (!seg_overridable(mn->text)) {
            /* 有内存操作数 → 指引写到方括号外的那种写法；纯寄存器操作数
             * 与无操作数指令一样，是「没有可超越的内存访问」。 */
            bool has_mem = false;
            for (int k = 0; k < ol->n; k++) {
                if (ol->ops[k].kind == OP_MEM) {
                    has_mem = true;
                }
            }
            if (has_mem) {
                diag_error_c_at("AS173", a->file, line, col,
                                "instruction '%s' has explicit operands: write "
                                "the segment override on the operand ('%s:[...]')",
                                mn->text, prefix_name(pfx));
            } else {
                diag_error_c_at("AS174", a->file, line, col,
                                "instruction '%s' has no implicit memory access, "
                                "so it cannot take segment prefix '%s'",
                                mn->text, prefix_name(pfx));
            }
            return false;
        }
        return true;
    }

    const StrInsnDef *d = string_lookup(mn->text);
    if (ol->n != 0) {
        diag_error_c_at("AS175", a->file, line, col,
                        "'%s' requires a string instruction without operands",
                        prefix_name(pfx));
        return false;
    }
    if (!d || (pfx == PFX_REP) == d->cond) {
        diag_error_c_at("AS176", a->file, line, col,
                        "'%s' cannot be used with instruction '%s'",
                        prefix_name(pfx), mn->text);
        return false;
    }
    return true;
}

/* 写出发射顺序中的前缀字节：rep/repe 均编码为 F3；段前缀按 SDM 的
 * 26/2E/36/3E/64/65（与 es/cs/ss/ds/fs/gs 的编码域 0..5 同序）。 */
static unsigned prefix_byte(PrefixKind pfx) {
    switch (pfx) {
    case PFX_REPNE:
        return 0xF2;
    case PFX_LOCK:
        return 0xF0;
    case PFX_ES:
        return 0x26;
    case PFX_CS:
        return 0x2E;
    case PFX_SS:
        return 0x36;
    case PFX_DS:
        return 0x3E;
    case PFX_FS:
        return 0x64;
    case PFX_GS:
        return 0x65;
    default:
        return 0xF3;
    }
}

/* ================================================================
 * 浮点指令编码：SSE 标量 / 打包逻辑
 * ================================================================ */

/* xmm/m 形式的 SSE 编码：强制前缀 + REX + 1..3 字节操作码 + ModRM。 */

/* ---------------- SSE4.1：插入/提取 ---------------- */

/* 提取 8 位立即数并校验范围；成功时 *v 为值。 */
static bool sse_imm8_operand(Asm *a, const Operand *imm, int line, int col,
                             int64_t *v) {
    if (lang_fmt_is_obj(a->format) && imm->kind == OP_IMM &&
        expr_has_symbol(a, imm->imm)) {
        diag_error_c_at("AS177", a->file, imm->line, imm->col,
                        "symbol reference is not allowed in an 8-bit immediate");
        return false;
    }
    if (imm->kind != OP_IMM) {
        diag_error_c_at("AS096", a->file, imm->line, imm->col,
                        "instruction requires an 8-bit immediate operand");
        return false;
    }
    if (!eval_maybe_symbol(a, imm->imm, v, REF_ACC_ADDR) ||
        !check_value(a, *v, 8, false, line, col, "immediate")) {
        return false;
    }
    return true;
}

/* 提取 32 位立即数（XOP 的 +id，TBM bextr）并校验范围；成功时 *v 为值。
 * 对象格式下拒绝符号引用，与 VEX/XOP 的 +ib 口径一致（AS199 的文案不
 * 绑定立即数宽度）；常量按无符号 32 位值域检查。 */
static bool xop_imm32_operand(Asm *a, const Operand *imm, const char *mn,
                              int line, int col, int64_t *v) {
    if (lang_fmt_is_obj(a->format) && imm->kind == OP_IMM &&
        expr_has_symbol(a, imm->imm)) {
        diag_error_c_at("AS199", a->file, imm->line, imm->col,
                        "symbol reference is not allowed in the immediate "
                        "operand of '%s'", mn);
        return false;
    }
    if (!eval_maybe_symbol(a, imm->imm, v, REF_ACC_ADDR) ||
        !check_value(a, *v, 32, false, line, col, "immediate")) {
        return false;
    }
    return true;
}

/* ================================================================
 * 整数扩展指令编码
 * ================================================================ */

/* 判断助记符是否以前缀开头（大小写不敏感），返回后缀起始位置。 */

/* cmovcc/setcc 的条件码：复用 jcc 的条件表。 */

/* in/out：累加器固定为 al/ax/eax，端口为 dx 或 8 位立即数。 */
static bool enc_in_out(Asm *a, OperandList *ol, const char *mn, SBuf *b,
                       int line, int col) {
    bool is_in = strcasecmp(mn, "in") == 0;

    if (!expect_nops(a, mn, ol->n, 2, line, col)) {
        return false;
    }
    Operand *acc = is_in ? &ol->ops[0] : &ol->ops[1];
    Operand *port = is_in ? &ol->ops[1] : &ol->ops[0];

    if (acc->kind != OP_REG || !reg_is_gpr(acc->reg) ||
        acc->reg->code != 0 || acc->reg->high8 ||
        (acc->reg->width != 1 && acc->reg->width != 2 &&
         acc->reg->width != 4)) {
        diag_error_c_at("AS178", a->file, acc->line, acc->col,
                        "'%s' accumulator must be al, ax or eax", mn);
        return false;
    }
    int w = acc->reg->width;

    if (width_needs_i386(a, w)) {
        diag_error_c_at("AS179", a->file, acc->line, acc->col,
                        "32-bit operand of '%s' requires 80386 or later", mn);
        return false;
    }
    /* 累加器的操作数尺寸前缀（ADR-0020 D1）：16 位模式下用 eax 要发
     * 0x66，32/64 位模式下用 ax 要发 0x66。rax 不存在（见上方宽度校验）。 */
    int size_pfx = want_size_prefix(a, w);

    if (port->kind == OP_REG) {
        if (!reg_is_gpr(port->reg) || port->reg->code != 2 ||
            port->reg->width != 2) {
            diag_error_c_at("AS180", a->file, port->line, port->col,
                            "'%s' port register must be dx", mn);
            return false;
        }
        if (size_pfx) {
            put8(b, 0x66);
        }
        put8(b, is_in ? (w == 1 ? 0xEC : 0xED)
                      : (w == 1 ? 0xEE : 0xEF));
        return true;
    }
    if (port->kind == OP_IMM) {
        if (lang_fmt_is_obj(a->format) && expr_has_symbol(a, port->imm)) {
            diag_error_c_at("AS177", a->file, port->line, port->col,
                            "symbol reference is not allowed in an 8-bit "
                            "immediate");
            return false;
        }
        int64_t v;
        if (!eval_maybe_symbol(a, port->imm, &v, REF_ACC_ADDR)) {
            return false;
        }
        if (!check_value(a, v, 8, false, line, col, "an 8-bit port number")) {
            return false;
        }
        if (size_pfx) {
            put8(b, 0x66);
        }
        put8(b, is_in ? (w == 1 ? 0xE4 : 0xE5)
                      : (w == 1 ? 0xE6 : 0xE7));
        put_le(b, (uint64_t)v, 1);
        return true;
    }
    diag_error_c_at("AS181", a->file, port->line, port->col,
                    "'%s' port operand must be dx or an 8-bit immediate", mn);
    return false;
}

/* sgdt/sidt/lgdt/lidt/invlpg：0F 01 /ext，仅内存操作数。
 * feat 是「除 80286 之外的额外能力要求」（invlpg 属 80386），0 表示无。 */
static bool enc_desc_mem(Asm *a, OperandList *ol, const char *mn, int ext,
                         CpuFeat feat, int want_width, SBuf *b, int line,
                         int col) {
    /* 手写编码器不经过模式数据库，映射级门控抓不到，须在入口判一次
     * （见 enc_insn_db 的同名规则）。0F 双字节空间本身是 80286 才有的，
     * 故 I286 恒判一次；invlpg 另需 80386——只在 I286 之上判 386 会把
     * 8086 的文案退化成「缺 i386」（BUG-022）。 */
    if (!cpu_allows(a, CPU_FEAT_I286, mn, line, col)) {
        return false;
    }
    if (!cpu_feat_is_zero(feat) && !cpu_allows(a, feat, mn, line, col)) {
        return false;
    }
    if (!expect_nops(a, mn, ol->n, 1, line, col)) {
        return false;
    }
    Operand *m = &ol->ops[0];
    if (m->kind != OP_MEM) {
        diag_error_c_at("AS182", a->file, m->line, m->col,
                        "'%s' requires a memory operand", mn);
        return false;
    }
    if (m->width && want_width && m->width != want_width) {
        diag_error_c_at("AS120", a->file, line, col,
                        "operand size mismatch in '%s'",
                        mn);
        return false;
    }

    MemEnc me;
    bool   use_me = false;
    if (!m->rip_rel) {
        if (!mem_analyze(a, m, &me, 0, op_access(a, m))) {
            return false;
        }
        use_me = true;
    }
    int  rex = 0;
    bool need = false;
    if (!build_rex(a, false, ext, m, use_me ? &me : NULL, ol->ops, 1, line,
                   col, &rex, &need)) {
        return false;
    }
    if (need) {
        put8(b, rex);
    }
    put8(b, 0x0F);
    put8(b, 0x01);
    return emit_modrm(a, b, m, ext, use_me ? &me : NULL, line, col);
}

/* sldt/str/lldt/ltr/verr/verw（0F 00 /ext）与 smsw/lmsw（0F 01 /ext）。 */
static bool enc_desc_rm(Asm *a, OperandList *ol, const char *mn, bool map01,
                        int ext, bool allow_wide, SBuf *b, int line, int col) {
    /* 同 enc_desc_mem：手写路径的 0F 映射级门控。 */
    if (!cpu_allows(a, CPU_FEAT_I286, mn, line, col)) {
        return false;
    }
    if (!expect_nops(a, mn, ol->n, 1, line, col)) {
        return false;
    }
    Operand *op = &ol->ops[0];
    int      w = 2;

    if (op->kind == OP_REG) {
        if (!reg_is_gpr(op->reg)) {
            diag_error_c_at("AS183", a->file, op->line, op->col,
                            "'%s' requires a 16-bit register or memory operand",
                            mn);
            return false;
        }
        w = op->reg->width;
        if (w != 2 && !(allow_wide && (w == 4 || w == 8))) {
            diag_error_c_at("AS184", a->file, op->line, op->col,
                            allow_wide
                            ? "'%s' requires a 16-, 32- or 64-bit register"
                            : "'%s' requires a 16-bit register",
                            mn);
            return false;
        }
        /* 16 位模式没有 r64 形式；缺这道检查会静默按 r/m16 编码。 */
        if (w == 8 && a->bits != 64) {
            diag_error_c_at("AS185", a->file, op->line, op->col,
                            "64-bit operand is not available in %d-bit mode",
                            a->bits);
            return false;
        }
        /* 32 位形式是 80386 才有的（sldt/str/smsw 的 0x66 版）。 */
        if (width_needs_i386(a, w)) {
            diag_error_c_at("AS179", a->file, op->line, op->col,
                            "32-bit operand of '%s' requires 80386 or later", mn);
            return false;
        }
    } else if (op->kind == OP_MEM) {
        if (op->width && op->width != 2) {
            diag_error_c_at("AS120", a->file, line, col,
                            "operand size mismatch in '%s'", mn);
            return false;
        }
    } else {
        diag_error_c_at("AS183", a->file, op->line, op->col,
                        "'%s' requires a 16-bit register or memory operand", mn);
        return false;
    }

    MemEnc me;
    bool   use_me = false;
    if (op->kind == OP_MEM && !op->rip_rel) {
        if (!mem_analyze(a, op, &me, 0, op_access(a, op))) {
            return false;
        }
        use_me = true;
    }
    /* 操作数大小前缀（ADR-0011）：sldt/str/smsw 的寄存器目的宽度随
     * 0x66 变化（16/32/64 三种形式），故寄存器目的在「宽度 != 模式
     * 默认宽度」时发 0x66；内存形式的宽度由操作码固定为 r/m16，
     * 66 不改语义，照 NASM 不发。0x66 是 legacy 前缀，必须在 REX 之前。 */
    bool size_pfx = allow_wide && op->kind == OP_REG &&
                    want_size_prefix(a, w);
    int  rex = 0;
    bool need = false;
    if (!build_rex(a, w == 8, ext, op, use_me ? &me : NULL, ol->ops, 1, line,
                   col, &rex, &need)) {
        return false;
    }
    if (size_pfx) {
        put8(b, 0x66);
    }
    if (need) {
        put8(b, rex);
    }
    put8(b, 0x0F);
    put8(b, map01 ? 0x01 : 0x00);
    return emit_modrm(a, b, op, ext, use_me ? &me : NULL, line, col);
}

/* setcc：0F 90+cc /r，目标为 8 位寄存器或内存；内存需显式宽度。 */

/* ================================================================
 * 浮点指令编码：AVX/AVX2（VEX）
 * ================================================================ */

/* 向量寄存器：xmm（16 字节）或 ymm（32 字节）。 */
/* 向量寄存器（含 zmm：16/32/64 位）。 */
static bool is_vec_reg_any(const Operand *op) {
    return op->kind == OP_REG && op->reg &&
           (op->reg->width == 16 || op->reg->width == 32 ||
            op->reg->width == 64);
}

static bool is_vec_reg(const Operand *op) {
    return op->kind == OP_REG &&
           (op->reg->width == 16 || op->reg->width == 32);
}

/* VEX 与 legacy SSE 的 ModRM.rm 只有 REX.B 一位扩展，只能寻址 0..15 号
 * 向量寄存器；xmm16-31 / ymm16-31 是 AVX-512（EVEX）专有。缺这道检查
 * 时 bit4 会被悄悄丢掉，编成另一个寄存器——RISK-01 那一类静默错误。 */
static bool check_vec_rm_range(Asm *a, const Operand *rm, const char *mn) {
    if (!rm->reg || rm->reg->code <= 15) {
        return true;
    }
    diag_error_c_at("AS186", a->file, rm->line, rm->col,
                    "register '%s' is not encodable by '%s': xmm/ymm 16-31 "
                    "require an EVEX form",
                    rm->reg->name, mn);
    return false;
}

/* 发射 VEX 前缀（2 或 3 字节）。r/x/bl 分别为 ModRM.reg、SIB.index、
 * ModRM.rm/base 的高位。 */
static void emit_vex_prefix(SBuf *b, int map, int pp, bool w, int l,
                            int vvvv, bool r, bool x, bool bl) {
    if (map == 1 && !w && !x && !bl) {
        /* 2 字节 VEX：C5 R̄ vvvv L pp */
        put8(b, 0xC5);
        put8(b, (unsigned)(((r ? 0 : 1) << 7) | ((~vvvv & 0xF) << 3) |
                           (l << 2) | pp));
    } else {
        /* 3 字节 VEX：C4 R̄X̄B̄ mmmmm | W vvvv L pp */
        put8(b, 0xC4);
        put8(b, (unsigned)(((r ? 0 : 1) << 7) | ((x ? 0 : 1) << 6) |
                           ((bl ? 0 : 1) << 5) | (map & 0x1F)));
        put8(b, (unsigned)((w ? 0x80 : 0) | ((~vvvv & 0xF) << 3) |
                           (l << 2) | pp));
    }
}

/* 发射 XOP 前缀（3 字节：8F R̄X̄B̄|map | W v̄vvv L pp）。字段语义与 VEX
 * 三字节形式相同，只是首字节为 0x8F、map 取 8/9/10（ADR-0153）。 */
static void emit_xop_prefix(SBuf *b, int map, int pp, bool w, int l,
                            int vvvv, bool r, bool x, bool bl) {
    put8(b, 0x8F);
    put8(b, (unsigned)(((r ? 0 : 1) << 7) | ((x ? 0 : 1) << 6) |
                       ((bl ? 0 : 1) << 5) | (map & 0x1F)));
    put8(b, (unsigned)((w ? 0x80 : 0) | ((~vvvv & 0xF) << 3) |
                       (l << 2) | pp));
}

/* VEX 前缀 + 可选操作码 + ModRM。
 *
 * map：1=0F、2=0F38、3=0F3A；pp：0、1=66、2=F3、3=F2。
 * l：0=128 位、1=256 位；vvvv：第二源寄存器（无第二源时传 0xF）。
 * reg_field：ModRM.reg；rm：ModRM.rm 操作数。
 * vec_rm：rm 必须是向量寄存器；kreg_rm：rm 必须是掩码寄存器；
 * tmm_rm：rm 必须是 tile 寄存器；force_sib：内存操作数强制带 SIB
 * （m512sib，AMX）。三者都为 false 时 rm 必须是通用寄存器。
 * rm_vec_w：向量 rm 的期望宽度（0 表示随 l）；mem_w：内存期望宽度
 * （0 表示随向量宽度，-1 表示不检查）。xop 为真时发射 XOP 前缀（map 8/9/10）。 */
static bool emit_vex_modrm(Asm *a, SBuf *b, int map, int pp, bool w, int l,
                           int vvvv, int reg_field, const unsigned char *opc,
                           int nopc, const Operand *rm, bool vec_rm,
                           bool kreg_rm, bool tmm_rm, int rm_vec_w, int mem_w,
                           bool xop, bool force_sib,
                           const char *mn, int line, int col) {
    if (reg_field < 0 || reg_field > 15 || vvvv < 0 || vvvv > 15) {
        diag_error_c_at("AS187", a->file, line, col,
                        "invalid VEX register encoding");
        return false;
    }
    if (rm->kind == OP_REG) {
        if (kreg_rm) {
            if (!rm->reg || rm->reg->width != 0 || rm->reg->mmx ||
                rm->reg->code > 7) {
                diag_error_c_at("AS188", a->file, rm->line, rm->col,
                                "'%s' requires a mask register", mn);
                return false;
            }
        } else if (tmm_rm) {
            /* 类型匹配已保证是 tile 寄存器；这里只防内部错配。 */
            if (!rm->reg || !rm->reg->tmm) {
                return false;
            }
        } else if (vec_rm) {
            if (!is_vec_reg(rm)) {
                diag_error_c_at("AS189", a->file, rm->line, rm->col,
                                "'%s' requires an xmm or ymm register or memory "
                                "operand",
                                mn);
                return false;
            }
            if (!check_vec_rm_range(a, rm, mn)) {
                return false;
            }
            int want = rm_vec_w ? rm_vec_w : (l ? 32 : 16);
            if (rm->reg->width != want) {
                diag_error_c_at("AS120", a->file, rm->line, rm->col,
                                "operand size mismatch in '%s'", mn);
                return false;
            }
        } else if (!reg_is_gpr(rm->reg) || rm->reg->high8) {
            diag_error_c_at("AS190", a->file, rm->line, rm->col,
                            "'%s' requires a general-purpose register or memory "
                            "operand",
                            mn);
            return false;
        }
    } else if (rm->kind == OP_MEM) {
        if (mem_w > 0) {
            if (rm->width != 0 && rm->width != mem_w) {
                diag_error_c_at("AS120", a->file, line, col,
                                "operand size mismatch in '%s'", mn);
                return false;
            }
        } else if (mem_w == 0) {
            if (l == 0) {
                if (rm->width != 0 && rm->width != 16) {
                    diag_error_c_at("AS120", a->file, line, col,
                                    "operand size mismatch in '%s'", mn);
                    return false;
                }
            } else if (rm->width != 0) {
                /* 256 位内存操作数没有对应的显式宽度前缀 */
                diag_error_c_at("AS120", a->file, line, col,
                                "operand size mismatch in '%s'", mn);
                return false;
            }
        }
    } else {
        diag_error_c_at("AS191", a->file, rm->line, rm->col,
                        "'%s' requires a register or memory operand", mn);
        return false;
    }

    MemEnc me = {0};
    bool   use_me = false;
    if (rm->kind == OP_MEM && !rm->rip_rel) {
        if (!mem_analyze(a, rm, &me, 0, op_access(a, rm))) {
            return false;
        }
        use_me = true;
    }
    /* AMX 的 m512sib（ADR-0159 D2）：即使没有变址也必须保留 SIB，
     * index=4 表示「步长 0」。mem_analyze 只在有变址或基址为 rsp
     * 时才置 has_sib；带基址的其余情况在这里补齐。 */
    if (force_sib && use_me && !me.has_sib && rm->base) {
        me.has_sib = true;
        me.rm = 4;
        me.sib_base = rm->base->code & 7;
        me.sib_index = rm->index ? (rm->index->code & 7) : 4;
        me.sib_scale = rm->scale ? rm->scale : 1;
    }

    bool ext_r = reg_field >= 8;
    bool ext_x = use_me && me.rex_x;
    bool ext_b = rm->kind == OP_REG ? rm->reg->code >= 8
                                    : (use_me && me.rex_b);
    if (xop) {
        emit_xop_prefix(b, map, pp, w, l, vvvv, ext_r, ext_x, ext_b);
    } else {
        emit_vex_prefix(b, map, pp, w, l, vvvv, ext_r, ext_x, ext_b);
    }
    for (int i = 0; i < nopc; i++) {
        put8(b, opc[i]);
    }
    return emit_modrm(a, b, rm, reg_field, use_me ? &me : NULL, line, col);
}

/* EVEX 前缀（4 字节：62 P0 P1 P2）。
 * map：1=0F、2=0F38、3=0F3A、4=MAP4（APX，ADR-0170）、5=MAP5、6=MAP6
 * （与 InsnForm.map 一致，ADR-0133）；ll：0=128、1=256、2=512；
 * vvvv：NDS/NDD 源（无第二源传 0xF）。
 * p0_ext：P0 高四位（R3/X3/B3/R4 补码位，由调用方按操作数计算）；
 * v4：P2 bit3（V4）。常规形式是 vvvv 的 bit4 补码；VSIB 形式
 * （gather/scatter，vvvv 恒为保留值）改由索引寄存器的 bit4 占用；
 * b：EVEX.b（广播/SAE）；z：零合并；aaa：掩码 0..7。
 * P1 的 bit2 是 AVX-512 固定位，恒为 1（早期版本误把它当作索引
 * bit4 的补码位，见 design-insn-tables.md §4.1）。 */
static void emit_evex_prefix(SBuf *b, int map, int pp, bool w, int ll,
                             int vvvv, int p0_ext, bool v4, bool br, bool z,
                             int aaa) {
    /* P0 bit3 在常规 EVEX 里是保留位（必须为 0），只有 APX map4 把它
     * 借作 rm 的 bit4（B4 补码，ADR-0172 D2）。掩码按 map 分开取，
     * 其它映射的 bit3 恒不参与，字节与放宽前一致。 */
    int p0_mask = map == 4 ? 0xF8 : 0xF0;
    put8(b, 0x62);
    put8(b, (unsigned)((p0_ext & p0_mask) | (map & 0x0F)));
    put8(b, (unsigned)((w ? 0x80 : 0) | 0x04 | ((~vvvv & 0xF) << 3) |
                       (pp & 3)));
    put8(b, (unsigned)((z ? 0x80 : 0) | ((ll & 3) << 5) | (br ? 0x10 : 0x00) |
                       (v4 ? 0x08 : 0x00) | (aaa & 7)));
}

/* EVEX 前缀 + 操作码 + ModRM。disp8 按元组 N 压缩（N=0 时恒 disp32）。
 * vec_rm：rm 必须是向量寄存器；kreg_rm：rm 必须是掩码寄存器。 */
static bool emit_evex_modrm(Asm *a, SBuf *b, int map, int pp, bool w, int ll,
                            int vvvv, int reg_field, const unsigned char *opc,
                            int nopc, const Operand *rm, bool vec_rm,
                            bool kreg_rm, int rm_vec_w, int mem_w, int tuple_n,
                            bool z, int aaa, bool br, const char *mn, int line,
                            int col, int scc, int dfv) {
    if (reg_field < 0 || reg_field > 31 || vvvv < 0 || vvvv > 31) {
        diag_error_c_at("AS192", a->file, line, col,
                        "invalid EVEX register encoding");
        return false;
    }
    if (rm->kind == OP_REG) {
        if (kreg_rm) {
            /* 掩码寄存器 k0..k7 直接编码在 ModRM.rm 的 3 位中，无扩展位。 */
            if (!rm->reg || rm->reg->width != 0 || rm->reg->mmx ||
                rm->reg->code > 7) {
                diag_error_c_at("AS188", a->file, rm->line, rm->col,
                                "'%s' requires a mask register", mn);
                return false;
            }
        } else if (vec_rm) {
            if (!is_vec_reg_any(rm)) {
                diag_error_c_at("AS193", a->file, rm->line, rm->col,
                                "'%s' requires an xmm, ymm or zmm register or "
                                "memory operand",
                                mn);
                return false;
            }
            int want = rm_vec_w ? rm_vec_w
                                : (ll == 0 ? 16 : (ll == 1 ? 32 : 64));
            if (rm->reg->width != want) {
                diag_error_c_at("AS120", a->file, rm->line, rm->col,
                                "operand size mismatch in '%s'", mn);
                return false;
            }
        } else if (rm->reg && rm->reg->tmm && rm->reg->code <= 7) {
            /* AMX-AVX512（ADR-0161）：tmm 直接编码在 ModRM.rm 的 3 位中。 */
        } else if (!reg_is_gpr(rm->reg) || rm->reg->high8) {
            diag_error_c_at("AS190", a->file, rm->line, rm->col,
                            "'%s' requires a general-purpose register or memory "
                            "operand",
                            mn);
            return false;
        }
    } else if (rm->kind == OP_MEM) {
        if (rm->vsib) {
            /* VSIB（gather/scatter）：内存操作数没有显式宽度语义，NASM
             * 接受 `dword [rax+xmm2]` 但忽略它，字节与无前缀一致。 */
        } else if (mem_w > 0) {
            if (rm->width != 0 && rm->width != mem_w) {
                diag_error_c_at("AS120", a->file, line, col,
                                "operand size mismatch in '%s'", mn);
                return false;
            }
        } else if (mem_w == 0) {
            if (ll == 0) {
                if (rm->width != 0 && rm->width != 16) {
                    diag_error_c_at("AS120", a->file, line, col,
                                    "operand size mismatch in '%s'", mn);
                    return false;
                }
            } else if (rm->width != 0) {
                /* 256/512 位内存操作数没有对应的显式宽度前缀 */
                diag_error_c_at("AS120", a->file, line, col,
                                "operand size mismatch in '%s'", mn);
                return false;
            }
        }
    } else {
        diag_error_c_at("AS191", a->file, rm->line, rm->col,
                        "'%s' requires a register or memory operand", mn);
        return false;
    }

    MemEnc me = {0};
    bool   use_me = false;
    if (rm->kind == OP_MEM && !rm->rip_rel) {
        /* TFV：全向量元组，N 随形式宽度（128/256/512 -> 16/32/64）。
         * T1S（VSIB）在数据行里直接登记为元素字节数（T4/T8）。 */
        int n = tuple_n == 0xFF ? (16 << ll) : tuple_n;
        if (!mem_analyze(a, rm, &me, n, op_access(a, rm))) {
            return false;
        }
        use_me = true;
    }

    /* P0 高四位（均为"未占用该扩展位时置 1"）：
     *   R3 = reg 的 bit3，R4 = reg 的 bit4；
     *   B3 = rm/base 的 bit3；向量寄存器 rm 的 bit4（B4）占用 X3
     *   槽位；内存操作数的 X3 为索引 bit3。
     * 索引 bit4：常规 SIB 的 GPR 索引最大 15，该位恒为 0；VSIB 的向量
     * 索引可达 31，其 bit4 由 P2 的 V' 承载（见下）。 */
    int p0_ext = (reg_field & 8 ? 0x00 : 0x80) |
                 (reg_field & 16 ? 0x00 : 0x10);
    if (rm->kind == OP_REG) {
        /* APX map4（ADR-0172 D2）：rm 的 bit4 走 P0 bit3，且**不取补**
         * （NASM 实测：r16/r31 该位为 1，rax 为 0），也不占用向量形式的
         * X3（bit6）槽位。 */
        if (map == 4) {
            /* X3 槽位不参与（恒置 1），rm 的 bit4 直接落 P0 bit3。 */
            p0_ext |= 0x40 | (rm->reg->code & 8 ? 0x00 : 0x20) |
                      (rm->reg->code & 16 ? 0x08 : 0x00);
        } else {
            p0_ext |= (rm->reg->code & 8 ? 0x00 : 0x20) |
                      (rm->reg->code & 16 ? 0x00 : 0x40);
        }
    } else {
        p0_ext |= (rm->base && (rm->base->code & 8) ? 0x00 : 0x20) |
                  (rm->index && (rm->index->code & 8) ? 0x00 : 0x40);
    }
    /* VSIB：vvvv 是保留值，V' 被借用为索引寄存器的 bit4（补码）。 */
    bool vsib = rm->kind == OP_MEM && rm->vsib;
    bool v4 = vsib ? !(rm->index->code & 16) : !(vvvv & 16);

    if (scc >= 0) {
        /* APX SCC（ADR-0196）：P1 的 vvvv 是 DFV 直接值，P2 = 0b000 d ssss。
         * ND 恒 0，故 byte3 高 4 位全 0；LL/NF/aaa/V4 都不参与。 */
        put8(b, 0x62);
        put8(b, (unsigned)((p0_ext & 0xF8) | 4));
        put8(b, (unsigned)((w ? 0x80 : 0) | 0x04 |
                           ((dfv & 0x0F) << 3) | (pp & 3)));
        put8(b, (unsigned)(scc & 0x0F));
    } else {
        emit_evex_prefix(b, map, pp, w, ll, vvvv, p0_ext, v4, br, z, aaa);
    }
    for (int i = 0; i < nopc; i++) {
        put8(b, opc[i]);
    }
    return emit_modrm(a, b, rm, reg_field, use_me ? &me : NULL, line, col);
}

/* 传统 SSE 前缀 + REX + 转义 + 操作码 + ModRM。
 *
 * map：1=0F、2=0F38、3=0F3A；pp：0、1=66、2=F3、3=F2（强制前缀）。
 * vec_rm：rm 必须是 xmm 寄存器（否则为通用寄存器）；rm_vec_w：向量 rm
 * 的期望宽度；mem_w：内存期望宽度（0 表示不检查）。 */
static bool emit_legacy_modrm(Asm *a, SBuf *b, int map, int pp, bool w,
                              int reg_field, unsigned char opc,
                              const Operand *rm, bool vec_rm, bool mmx_rm,
                              int rm_vec_w, int mem_w, const char *mn,
                              int line, int col) {
    if (reg_field < 0 || reg_field > 15) {
        diag_error_c_at("AS194", a->file, line, col,
                        "invalid ModRM register encoding");
        return false;
    }
    if (rm->kind == OP_REG) {
        if (vec_rm) {
            if (!is_vec_reg(rm) || rm->reg->width != rm_vec_w) {
                diag_error_c_at("AS120", a->file, rm->line, rm->col,
                                "operand size mismatch in '%s'", mn);
                return false;
            }
            if (!check_vec_rm_range(a, rm, mn)) {
                return false;
            }
        } else if (mmx_rm) {
            if (!rm->reg || !rm->reg->mmx) {
                diag_error_c_at("AS195", a->file, rm->line, rm->col,
                                "'%s' requires an mm register", mn);
                return false;
            }
        } else if (!reg_is_gpr(rm->reg)) {
            diag_error_c_at("AS190", a->file, rm->line, rm->col,
                            "'%s' requires a general-purpose register or memory "
                            "operand",
                            mn);
            return false;
        }
    } else if (rm->kind == OP_MEM) {
        if (mem_w > 0 && rm->width != 0 && rm->width != mem_w) {
            diag_error_c_at("AS120", a->file, line, col,
                            "operand size mismatch in '%s'", mn);
            return false;
        }
    } else {
        diag_error_c_at("AS191", a->file, rm->line, rm->col,
                        "'%s' requires a register or memory operand", mn);
        return false;
    }

    MemEnc me = {0};
    bool   use_me = false;
    if (rm->kind == OP_MEM && !rm->rip_rel) {
        if (!mem_analyze(a, rm, &me, 0, op_access(a, rm))) {
            return false;
        }
        use_me = true;
    }

    static const unsigned char pfx[] = {0, 0x66, 0xF3, 0xF2};
    int pp1 = pp & 3;
    int pp2 = (pp >> 2) & 3;
    if (pfx[pp1] != 0) {
        put8(b, pfx[pp1]);
    }
    if (pfx[pp2] != 0) {
        put8(b, pfx[pp2]);
    }
    int  rex = 0;
    bool need_rex = false;
    if (!build_rex(a, w, reg_field, rm, use_me ? &me : NULL, rm, 1, line, col,
                   &rex, &need_rex)) {
        return false;
    }
    if (need_rex) {
        put8(b, (unsigned)rex);
    }
    put8(b, 0x0F);
    if (map >= 2) {
        put8(b, map == 2 ? 0x38 : 0x3A);
    }
    put8(b, opc);
    return emit_modrm(a, b, rm, reg_field, use_me ? &me : NULL, line, col);
}

/* ================================================================
 * 指令模式引擎（tools/insns.dat 驱动）
 *
 * 模式数据由生成的 lang_insn_tables.h 提供。引擎按声明顺序尝试助记
 * 符的各形式，第一条完全匹配者胜出；全部失败时报告匹配进展最深的
 * 形式的失败原因。
 * ================================================================ */

/* 单个操作数的匹配结果。 */
#define MATCH_OK 0
#define MATCH_KIND 1        /* 操作数种类/类型不符 */
#define MATCH_WIDTH 2       /* 向量宽度或内存显式宽度不符 */
#define MATCH_NEED_SIZE 3   /* 内存操作数缺少必需的显式宽度 */

/* InsnOpDesc.kind 取值（与生成器 TYPE_WORDS 的 K_* 一致）。 */
enum {
    OPK_VPATH = 0, /* 寄存器/内存，语义由 reg_w/mem_w 决定 */
    OPK_GPATH = 1, /* gpr 族：共享宽度语义 */
    OPK_FIXREG = 2, /* 固定寄存器（cl/ax） */
    OPK_ST = 3,
    OPK_ST0 = 4,
    OPK_IMM = 5,
    OPK_KREG = 6, /* 掩码寄存器 k0..k7（宽度 0 的特殊寄存器） */
    OPK_MMX = 7,  /* MMX 寄存器 mm0..mm7（宽度 0、mmx 标志为真） */
    OPK_SREG = 8, /* 段寄存器 es/cs/ss/ds（宽度 2、sreg 标志为真） */
    OPK_SFIX = 9, /* 固定段寄存器（push es 等操作码内置的 FIXED 形式） */
    OPK_FARPTR = 10, /* 远指针立即数 seg:off（两个 16 位常量） */
    OPK_MOFFS = 11,  /* 绝对地址内存（A0–A3：常量 16 位偏移、无 ModRM） */
    OPK_CREG = 12,   /* 控制寄存器 cr0/cr2-cr4/cr8：宽度 0、编码在 ModRM.reg */
    OPK_DREG = 13,   /* 调试寄存器 dr0-dr7：同上 */
    OPK_TREG = 14,   /* 测试寄存器 tr3-tr7：同上（长模式没有这一族） */
    OPK_TMM = 15     /* tile 寄存器 tmm0..tmm7（宽度 0、tmm 标志为真，AMX） */
};

/* InsnOpDesc.flags 位（与生成器 TYPE_WORDS 的 F_* 一致）。 */
enum {
    OPF_VEC = 1,       /* 寄存器必须是向量寄存器 */
    OPF_REG_ONLY = 2,  /* 不允许内存 */
    OPF_MEM_ONLY = 4,  /* 不允许寄存器 */
    OPF_FIXED_SRC = 8, /* 内存必须显式宽度且不参与共享 */
    OPF_NO_BYTE = 16,  /* 拒绝 8 位 */
    OPF_MEM_REQ = 32,  /* 内存缺显式宽度报 MATCH_NEED_SIZE */
    OPF_VEC_ANY = 64,  /* 寄存器必须是向量寄存器（含 zmm） */
    OPF_BCST = 128,    /* 内存必须是 {1toN} 广播形式（EVEX.b） */
    OPF_VSIB = 256,    /* VSIB 内存：变址必须是向量寄存器 */
    OPF_FAR = 512,     /* 必须写 far 操作数修饰符（远间接 m16:N） */
    OPF_NOSHARE = 1024, /* mem_w 只做宽度校验，不参与共享操作数宽度 */
    OPF_FAR_OK = 2048, /* far 可写可不写（mfarld：les/lds/lfs 的内存操作数） */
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
    OPE_TREG
};

/* MATCH_NEED_SIZE 的宽度提示（与生成器的 H_* 一致）。 */
enum { OPH_WORD, OPH_TWORD, OPH_BYTE, OPH_DWORD, OPH_DWQ };

/* gpr 族类型词匹配（kind=OPK_GPATH）。语义由 InsnOpDesc 驱动：
 * 新增类型词只需在生成器词汇表中登记，本函数无需改动。 */
static int match_gpr_desc(const Operand *op, const InsnOpDesc *d, int *gw) {
    if (op->kind == OP_MEM) {
        /* VSIB 变址只属于 gather/scatter 的专用类型词；GPR 形式拿到
         * `[ymm0]` 这类操作数会把它当普通 SIB 编出另一个寄存器。 */
        if (op->vsib) {
            return MATCH_KIND;
        }
        /* gpr 族的内存操作数没有远指针形式：写了 far 的写法由
         * emit_insn_form 统一拒绝（那里能给出一句准确的文案，
         * 在匹配阶段拒绝只会退化成「操作数必须是 al」这类噪声）。 */
        if (d->flags & OPF_REG_ONLY) {
            return MATCH_KIND;
        }
        if (op->width == 0) {
            if ((d->flags & OPF_MEM_REQ) || (d->flags & OPF_FIXED_SRC)) {
                return MATCH_NEED_SIZE;
            }
            /* 宽度由形式唯一确定的类型词（`r8/m8`）：把声明的宽度补进
             * 共享宽度。不补的话发射阶段 width == 0，`setz [rax]` 会报
             * `operand size required`——与 `setz al` 的寄存器分支不一致。
             * 现有 GPATH 类型词的 mem_w 全是 0，所以这一支只服务新词。 */
            if (d->mem_w > 0) {
                *gw = d->mem_w;
            }
            return MATCH_OK;
        }
        if (op->width != 1 && op->width != 2 && op->width != 4 &&
            op->width != 8) {
            return MATCH_WIDTH;
        }
        if (d->reg_w && op->width != d->reg_w) {
            return MATCH_WIDTH;
        }
        if (!d->reg_w && (d->flags & OPF_NO_BYTE) && op->width == 1) {
            return MATCH_WIDTH;
        }
        if (!(d->flags & OPF_FIXED_SRC)) {
            if (*gw && *gw != op->width) {
                return MATCH_WIDTH;
            }
            *gw = op->width;
        }
        return MATCH_OK;
    }
    if (op->kind == OP_REG) {
        if ((d->flags & OPF_MEM_ONLY) || !reg_is_gpr(op->reg)) {
            return MATCH_KIND;
        }
        int w = op->reg->width;
        if (d->reg_w) {
            if (w != d->reg_w) {
                return MATCH_WIDTH;
            }
        } else if ((d->flags & OPF_NO_BYTE) && w == 1) {
            return MATCH_WIDTH;
        }
        if (!(d->flags & OPF_FIXED_SRC)) {
            if (*gw && *gw != w) {
                return MATCH_WIDTH;
            }
            *gw = w;
        }
        return MATCH_OK;
    }
    return MATCH_KIND;
}

/* 寄存器/内存类型词匹配（kind=OPK_VPATH）：向量族与 r 族共用。 */
static int match_vpath_desc(const Operand *op, const InsnOpDesc *d, int *vw,
                            int *gw) {
    if (op->kind == OP_MEM) {
        /* 广播词（m32bcst/m64bcst）与 {1toN} 装饰符互为前提：
         * 装饰过的内存不匹配普通向量词，广播词不匹配裸内存。 */
        if ((op->bcst != 0) != ((d->flags & OPF_BCST) != 0)) {
            return MATCH_KIND;
        }
        /* 远内存词要求源码里写 far：`jmp [bx]` 是近间接跳转（FF /4），
         * 不能静默落到 FF /5 上。反方向（写了 far 却落到普通词）由
         * emit_insn_form 统一拒绝。 */
        if ((d->flags & OPF_FAR) && !op->far) {
            return MATCH_KIND;
        }
        /* VSIB 词与向量变址互为前提：普通内存词不接受 `[rax+xmm2]`，
         * VSIB 词也不接受 `[rax+rbx]` / `[rax]`（NASM 同样拒绝）。 */
        if (d->idx_w) {
            if (!op->vsib || !op->index || op->index->width != d->idx_w) {
                return MATCH_KIND;
            }
        } else if (op->vsib) {
            return MATCH_KIND;
        }
        if (d->mem_w == 0) {
            return MATCH_KIND;
        }
        /* 远内存（OPF_MEM_MODE）：宽度随模式，且显式宽度可覆盖
         * （`far dword [bx]` 在 16 位是 m16:32）。唯一能在这里否掉的是
         * 8 位——远指针没有 byte 形式。模式合法性要 `a->bits`，留给
         * 发射阶段判（ADR-0024 §8.3）。 */
        if (d->flags & OPF_MEM_MODE) {
            return op->width == 1 ? MATCH_WIDTH : MATCH_OK;
        }
        if (d->mem_w == -2) { /* 任意内存宽度 */
            return MATCH_OK;
        }
        /* 远指针装载源（`les`/`lds`，mem_w = -3）：宽度由目的寄存器定，
         * 显式宽度词必须与它一致（ADR-0030 D2）。目的寄存器在前，
         * 匹配到此处时 *gw 已就位。 */
        if (d->mem_w == -3) {
            if (op->width && op->width != 2 && op->width != 4) {
                return MATCH_WIDTH;
            }
            if (op->width && *gw && op->width != *gw) {
                return MATCH_WIDTH;
            }
            return MATCH_OK;
        }
        if (d->mem_w < 0) { /* 随 L：无显式宽度，或共享宽度为 16 时的 16 */
            if (op->width && op->width != 16) {
                return MATCH_WIDTH;
            }
            if (op->width == 16) {
                if (*vw && *vw != 16) {
                    return MATCH_WIDTH;
                }
                *vw = 16;
            }
            return MATCH_OK;
        }
        if ((d->flags & OPF_MEM_REQ) && op->width == 0) {
            return MATCH_NEED_SIZE;
        }
        if (op->width && op->width != d->mem_w) {
            return MATCH_WIDTH;
        }
        /* 固定宽度内存（m8/m16/m32/m64 等）为 GPR 形式提供共享宽度。
         * m16:16（OPF_NOSHARE）是例外：4 字节宽度只做校验，操作数宽度
         * 由另一个操作数（les/lds 的 r16）或 D16 决定。 */
        if (d->flags & OPF_NOSHARE) {
            return MATCH_OK;
        }
        if (*gw && *gw != d->mem_w) {
            return MATCH_WIDTH;
        }
        *gw = d->mem_w;
        return MATCH_OK;
    }
    if (d->reg_w < 0) { /* 仅内存 */
        return MATCH_KIND;
    }
    if (d->flags & OPF_VEC_ANY) {
        /* vzx 族：xmm/ymm/zmm，同一形式内等宽 */
        if (!is_vec_reg_any(op)) {
            return MATCH_KIND;
        }
        if (d->reg_w == 0) {
            if (*vw && op->reg->width != *vw) {
                return MATCH_WIDTH;
            }
            *vw = op->reg->width;
            return MATCH_OK;
        }
        return op->reg->width == d->reg_w ? MATCH_OK : MATCH_WIDTH;
    }
    if (d->flags & OPF_VEC) {
        if (!is_vec_reg(op)) {
            return MATCH_KIND;
        }
        if (d->reg_w == 0) { /* vx 族：共享宽度 */
            if (*vw && op->reg->width != *vw) {
                return MATCH_WIDTH;
            }
            *vw = op->reg->width;
            return MATCH_OK;
        }
        return op->reg->width == d->reg_w ? MATCH_OK : MATCH_WIDTH;
    }
    if (!reg_is_gpr(op->reg)) {
        return MATCH_KIND;
    }
    return op->reg->width == d->reg_w ? MATCH_OK : MATCH_WIDTH;
}

/* 绝对地址内存类型词匹配（kind=OPK_MOFFS）：`mov al, [0x1234]` 走
 * A0–A3，偏移直接跟在操作码后、没有 ModRM。只接受「无基址、无变址、
 * 无 rip 相对」的绝对地址；偏移可以是符号——16 位模式下偏移恒为 2 字节，
 * 第一趟未知按 0、第二趟求真值，两趟长度一致（ADR-0016）。
 * 模式边界由数据行的 B16 承担：`MOFFS` 只有 16 位四条行，
 * `bits != 16` 时它们在匹配阶段已被跳过。 */
static int match_moffs_desc(const Operand *op, const InsnOpDesc *d) {
    if (op->kind != OP_MEM || op->base || op->index || op->vsib ||
        op->rip_rel || !op->disp) {
        return MATCH_KIND;
    }
    if (op->width && op->width != d->mem_w) {
        return MATCH_WIDTH;
    }
    return MATCH_OK;
}

/* 匹配单个操作数与类型词；*vw 为形式内共享的向量宽度（0 表示未定，
 * 由首个向量寄存器确定），*gw 为形式内共享的通用寄存器宽度。
 * 语义全部由 INSN_OP_DESCS（生成于 lang_insn_tables.h）驱动。 */
static int match_insn_op(const Operand *op, int type, int *vw, int *gw) {
    const InsnOpDesc *d = &INSN_OP_DESCS[type];

    switch (d->kind) {
    case OPK_IMM:
        return op->kind == OP_IMM ? MATCH_OK : MATCH_KIND;
    case OPK_ST:
        return op->kind == OP_ST ? MATCH_OK : MATCH_KIND;
    case OPK_ST0:
        return op->kind == OP_ST && op->st == 0 ? MATCH_OK : MATCH_KIND;
    case OPK_FIXREG:
        return op->kind == OP_REG && reg_is_gpr(op->reg) &&
                       op->reg->width == d->reg_w &&
                       op->reg->code == d->reg_code
                   ? MATCH_OK
                   : MATCH_KIND;
    case OPK_KREG:
        /* 掩码寄存器：宽度 0 的特殊寄存器（k0..k7），可作 ModRM.reg、
         * ModRM.rm 与 VEX.vvvv 源（掩码指令为 VEX 编码）。
         * 必须排除 tmm：tile 寄存器同为宽度 0，但属于另一个编码域。 */
        return op->kind == OP_REG && op->reg && op->reg->width == 0 &&
                       !op->reg->mmx && !op->reg->tmm && op->reg->code <= 7
                   ? MATCH_OK
                   : MATCH_KIND;
    case OPK_TMM:
        /* tile 寄存器 tmm0..tmm7（AMX，ADR-0159）：宽度 0 且带 tmm 标志，
         * 与 k/mm 同域，只能靠标志区分。 */
        return (op->kind == OP_REG && op->reg && op->reg->tmm) ? MATCH_OK
                                                               : MATCH_KIND;
    case OPK_MMX:
        /* MMX 寄存器 mm0..mm7：宽度 0 但带 mmx 标志（与 k 同域，必须靠
         * 标志区分）。mm/m64 允许 64 位内存，其余形式只收寄存器。 */
        if (op->kind == OP_REG) {
            return op->reg && op->reg->mmx ? MATCH_OK : MATCH_KIND;
        }
        if (op->kind == OP_MEM && d->mem_w > 0) {
            if (op->width && op->width != d->mem_w) {
                return MATCH_WIDTH;
            }
            return MATCH_OK;
        }
        return MATCH_KIND;
    case OPK_SREG:
        /* 段寄存器：宽度同为 2，但要靠 sreg 标志与通用寄存器区分。
         * 段寄存器固有 16 位宽度，因此参与形式内的共享宽度——否则
         * `mov ax, es` / `mov word [bx], es` 会因另一操作数不提供宽度
         * 而落到「operand size required」。
         * 但它是**回填**而不是**强制**：`8C` 方向的写出宽度由 r/m 决定
         * （`mov eax, es` = `8C C0`、`mov rax, es` = `48 8C C0`），另一
         * 操作数已经给了宽度时就按它来——判 `!= 2` 会把这些写法误判成
         * 宽度冲突。内存目的不靠这里约束：`8C` 的 m 侧恒为 `m16`
         * （TC-068 硬件实测，三种前缀都只写 2 字节），`dword` / `qword`
         * 标注由类型词的 `mem_w` 在匹配阶段挡掉。 */
        if (op->kind != OP_REG || !op->reg || !op->reg->sreg) {
            return MATCH_KIND;
        }
        if (!*gw) {
            *gw = 2;
        }
        return MATCH_OK;
    case OPK_SFIX:
        return op->kind == OP_REG && op->reg && op->reg->sreg &&
                       op->reg->code == d->reg_code
                   ? MATCH_OK
                   : MATCH_KIND;
    case OPK_FARPTR:
        /* 远指针立即数（seg:off）只匹配 ptr1616，普通立即数也不匹配
         * 它——两种操作数在语法层就是不同种类。 */
        return op->kind == OP_FARPTR ? MATCH_OK : MATCH_KIND;
    case OPK_MOFFS:
        return match_moffs_desc(op, d);
    /* 控制/调试/测试寄存器（ADR-0022）：只认各自那一族的寄存器名，
     * 且**不碰共享宽度**（`gw`）——它们的宽度由指令隐含（16/32 位模式即 32 位、
     * 长模式即 64 位），操作数宽度只能来自 GPR 侧。 */
    case OPK_CREG:
        return (op->kind == OP_REG && op->reg && op->reg->creg) ? MATCH_OK
                                                                : MATCH_KIND;
    case OPK_DREG:
        return (op->kind == OP_REG && op->reg && op->reg->dreg) ? MATCH_OK
                                                                : MATCH_KIND;
    case OPK_TREG:
        return (op->kind == OP_REG && op->reg && op->reg->treg) ? MATCH_OK
                                                                : MATCH_KIND;
    case OPK_GPATH:
        return match_gpr_desc(op, d, gw);
    default:
        return match_vpath_desc(op, d, vw, gw);
    }
}

/* x87 形式：可选 WAIT 前缀 + 转义字节 + ModRM。
 * /m（x87mode=0）以组号作 ModRM.reg、内存操作数作 rm；
 * +st（x87mode=1）以 <基字节>+st(i).code 直接构成 ModRM。 */
static bool emit_x87_form(Asm *a, SBuf *b, const InsnForm *f,
                          OperandList *ol, int line, int col) {
    if (f->x87mode == 1) {
        unsigned idx = 0;
        for (unsigned i = 0; i < f->nops; i++) {
            if (f->ops[i] == INSN_OP_ST) {
                idx = ol->ops[i].st;
                break;
            }
        }
        if (f->wait) {
            put8(b, 0x9B);
        }
        put8(b, f->esc);
        put8(b, (unsigned)(f->opc + idx));
        return true;
    }

    const Operand *m = &ol->ops[0];
    MemEnc         me;
    bool           use_me = false;
    if (!m->rip_rel) {
        if (!mem_analyze(a, m, &me, 0, op_access(a, m))) {
            return false;
        }
        use_me = true;
    }
    int  rex = 0;
    bool need = false;
    if (!build_rex(a, false, f->opc, m, use_me ? &me : NULL, NULL, 0, line, col,
                   &rex, &need)) {
        return false;
    }
    if (f->wait) {
        put8(b, 0x9B);
    }
    if (need) {
        put8(b, rex);
    }
    put8(b, f->esc);
    return emit_modrm(a, b, m, f->opc, use_me ? &me : NULL, line, col);
}

/* 立即数后缀编码（与生成器 tools/gen_insn_tables.py 的 IMM_CODES 一致）。
 * ibs=符号扩展 imm8 短形式；n1=隐式 1，操作数写 1 但不发射立即数字节
 * （8086 的 D0/D1 移位，见 ADR-0010）。 */
#define IMM_IBS 3
#define IMM_IZ  7
#define IMM_N1  9
/* 零扩展的 32 位立即数（ADR-0032 D1）：4 字节、不做符号扩展、不发
 * REX.W。只有 `mov gpr64,imm` 的 `B8+r id` 用它——写 32 位目的寄存器，
 * 硬件零扩展进 r64，于是 0..0xFFFFFFFF 的常量比符号扩展形式短 1–5 字节。 */
#define IMM_IDZ 10

/* 通用寄存器形式：宽度由操作数共享推导。宽度 2 发射 0x66（N66 形式
 * 除外），宽度 8 发射 REX.W；D64（push/pop 等默认 64 位形式）不发射
 * REX.W，并在缺少显式宽度时按 64 位处理。 */
static bool emit_gpr_form(Asm *a, SBuf *b, const InsnDef *d,
                          const InsnForm *f, OperandList *ol, int gw, int line,
                          int col) {
    int imm_idx = -1, rm_idx = -1, reg_idx = -1, opc_idx = -1;
    int last = (int)f->nops - 1;

    if (f->imm) {
        imm_idx = (int)f->nops - 1;
        last--;
    }
    /* 末尾的 cl（shld/shrd 的 0F A5/0F AD）与立即数一样不进 ModRM：
     * 它是寄存器源，但编码上没有字段——生成器的 /s 校验早就按
     * 「跳过 imm/cl」定下 reg_idx 契约（gen_insn_tables.py），发射端
     * 必须一致，否则 /s 会把 cl 当成 reg 字段（code=1）编出错的 ModRM。 */
    if (last >= 0 && (int)f->ops[last] == (int)INSN_OP_CL) {
        last--;
    }
    if (f->modrm == 1) { /* /r */
        reg_idx = 0;
        rm_idx = last;
    } else if (f->modrm == 3) { /* /s */
        rm_idx = 0;
        reg_idx = last;
    } else if (f->modrm == 2) { /* /N：rm 恒为第一操作数 */
        rm_idx = 0;
    }

    int width = gw;
    /* `8C` 的寄存器目的宽度由 r/m 侧决定，段寄存器只「回填、不覆盖」共享
     * 宽度（`OPK_SREG` 在 gw 已有时不写 2）。共享宽度最终由段寄存器给出 2 时
     * 要在这里改成 r/m 的类型词宽度：`mov eax, es` 是 4（不发 66）、
     * `mov rax, es` 是 8（发 REX.W）。`8E` 方向不受影响——它的 r/m 侧
     * 是源，位宽不改变编码，宽度仍取 2（`N66` 不发 66）。
     * 内存目的（modrm != 3）不走这里：`8C` 的 m 侧恒 m16，宽度 2 就是真值
     * （TC-068 硬件实测三种前缀都只写 2 字节）。
     * 判据取「reg 侧是段寄存器且 rm 侧的类型词自带宽度」，不做助记符特判。 */
    if (f->modrm == 3 && reg_idx >= 0 && rm_idx >= 0 &&
        INSN_OP_DESCS[f->ops[reg_idx]].kind == OPK_SREG) {
        const InsnOpDesc *rd = &INSN_OP_DESCS[f->ops[rm_idx]];
        if (rd->kind == 0 && rd->reg_w > 0 && rd->mem_w > 0) {
            width = rd->reg_w;
        }
    }
    if (width == 0 && f->modrm == 5) {
        /* /f：操作码完全固定、没有 ModRM，操作数只参与匹配。操作数宽度
         * 由固定寄存器操作数给出（al=1、ax=2），只用于宽度校验与
         * 「16 位模式不接受 32/64 位操作数」的判断。 */
        for (unsigned i = 0; i < f->nops; i++) {
            if (ol->ops[i].kind == OP_REG && ol->ops[i].reg &&
                reg_is_gpr(ol->ops[i].reg)) {
                width = ol->ops[i].reg->width;
                break;
            }
        }
    }
    /* 远内存（OPF_MEM_MODE，`jmp far [mem]` 一类）：显式宽度优先，
     * 缺省取模式默认（bits 16 → m16:16、bits 32 → m16:32、
     * bits 64 → m16:64）。显式宽度的合法性按模式判：`qword` 只在
     * 64 位模式、`word` 不在 64 位模式（SDM：长模式只有 m16:32 与
     * m16:64；`far dword` 在长模式发无 REX.W 的 FF /5，与 NASM 3.02
     * 一致）——ADR-0024 §8.3。 */
    if (width == 0) {
        for (unsigned i = 0; i < f->nops; i++) {
            if (!(INSN_OP_DESCS[f->ops[i]].flags & OPF_MEM_MODE)) {
                continue;
            }
            const Operand *m = &ol->ops[i];
            int w = (m->kind == OP_MEM && m->width)
                        ? m->width
                        : (a->bits == 16 ? 2 : (a->bits == 32 ? 4 : 8));
            if (w == 2 && a->bits == 64) {
                diag_error_c_at("AS196", a->file, m->line, m->col,
                                "far pointer operand 'word' is not available "
                                "in 64-bit mode");
                return false;
            }
            if (w == 8 && a->bits != 64) {
                diag_error_c_at("AS197", a->file, m->line, m->col,
                                "far pointer operand 'qword' requires 64-bit "
                                "mode");
                return false;
            }
            width = w;
            break;
        }
    }
    if (width == 0 && f->d64) {
        width = 8;
    }
    /* D16：操作数宽度不由操作数给出（`m16` 的裸内存形式）。
     * NASM 方言取**模式默认宽度**（`bits 16/32/64` → 2/4/8）：`push [eax]`
     * 在 32 位下推 dword（NASM 出 `FF 30`），不是 tatum 方言的 16 位。 */
    if (width == 0 && f->d16) {
        width = a->nasm ? (a->bits == 16 ? 2 : (a->bits == 32 ? 4 : 8)) : 2;
    }
    /* iz：立即数宽度本身就是模式默认（`push imm` 的 `68` /n 形式没有
     * 操作数可供推导宽度）。按模式补上，`iz` 的 len/bits 随之正确——
     * bits 16 发 2 字节、bits 32/64 发 4 字节符号扩展（ADR-0025 D3）。 */
    if (width == 0 && f->imm == 7) {
        width = imm_target_width(a, 0);
    }
    if (width == 0 && ((f->modrm != 0 && f->modrm != 5) || f->imm == 7 ||
                       f->imm == 8)) {
        if (a->nasm) {
            /* NASM 方言：歧义尺寸按 **byte**（NASM 3.02 实测：`mov [eax],1`
             * → `C6 00 01`、`add [eax],1` → `80 00 01`、`inc [eax]` →
             * `FE 00`）。模式默认的 form（push/call/jmp）已在上面的 d16/
             * d64 分支取过宽度，不会落到这里。 */
            width = 1;
        } else {
            diag_error_c_at("AS198", a->file, line, col,
                            "operand size required for '%s' (add byte/word/dword/"
                            "qword)",
                            d->mn);
            return false;
        }
    }
    /* 64 位操作数在 16 位模式没有编码路径；32 位操作数由 0x66 承载
     * （ADR-0020 D2），宽度本身不再在这里拦。 */
    if (a->bits != 64 && width == 8) {
        diag_error_c_at("AS185", a->file, line, col,
                        "64-bit operand is not available in %d-bit mode",
                        a->bits);
        return false;
    }
    /* 32 位操作数是 80386 起才有的能力：`0x66` 在 8086/286 上根本不是
     * 前缀，静默发出去就是错码（判据见 width_needs_i386）。 */
    if (width_needs_i386(a, width)) {
        diag_error_c_at("AS179", a->file, line, col,
                        "32-bit operand of '%s' requires 80386 or later",
                        d->mn);
        return false;
    }

    /* elf64：mov r64, sym 强制 movabs（REX.W+B8+rd+imm64），
     * 不用 C7 imm32sx；两趟长度一致（10 字节）。内存目的操作数不满足
     * “r64” 条件，落到下方立即数符号检查（D7 报错）。 */
    if (lang_fmt_is_obj(a->format) && f->imm == 7 && width == 8 &&
        ol->ops[0].kind == OP_REG && strcasecmp(d->mn, "mov") == 0 &&
        !ol->ops[imm_idx].strict &&
        ol->ops[imm_idx].kind == OP_IMM &&
        expr_has_symbol(a, ol->ops[imm_idx].imm)) {
        const RegDef *r = ol->ops[0].reg;
        /* ADR-0180 D2：REX2 只换前缀，B8+rd 与 8 字节字段/重定位不变。
         * payload 的 W=1（写 64 位目的），B3/B4 取寄存器号 bit3/bit4。 */
        if (a->enc_rex2 || r->code >= 16) {
            if (!f->r2ok) {
                diag_error_c_at("AS269", a->file, line, col,
                                "register use requires an APX REX2 form of '%s'",
                                d->mn);
                return false;
            }
            unsigned payload = 0x08;
            if (r->code & 8) {
                payload |= 0x01;
            }
            if (r->code & 16) {
                payload |= 0x10;
            }
            put8(b, 0xD5);
            put8(b, payload);
        } else {
            put8(b, (unsigned)(0x48 | ((r->code & 8) ? 1 : 0)));
        }
        put8(b, (unsigned)(0xB8 | (r->code & 7)));
        if (a->pass == 2) {
            int64_t     field = 0;
            bool        has_reloc = false;
            const char *name = NULL;
            const char *wrt = NULL;
            int         sec_idx = -1;
            if (!eval_write(a, ol->ops[imm_idx].imm, &field, &has_reloc,
                            &name, &sec_idx, REF_ACC_ADDR, false, &wrt)) {
                return false;
            }
            uint32_t rtype   = LANG_R_X86_64_64;
            int64_t  raddend = field;
            if (wrt) {
                /* 64 位字段口径（ADR-0092 D2–D5）：`..gotpc`/`..plt` 只有
                 * 32 位字段语义，在此一律拒绝；`..gotoff`/`..got`/`..sym`
                 * 走 8 字节重定位。 */
                if (!wrt_field(a, wrt, false, 8, false, field, 0, &rtype,
                               &field, &raddend, ol->ops[imm_idx].line,
                               ol->ops[imm_idx].col)) {
                    return false;
                }
            }
            if (has_reloc) {
                if (!reloc_add(a, a->cur,
                               (uint32_t)(a->secs[a->cur].bytes.len + b->len),
                               rtype, name, sec_idx, raddend, line, col)) {
                    return false;
                }
            }
            put_le(b, (uint64_t)field, 8);
        } else {
            put_le(b, 0, 8);
        }
        return true;
    }

    int            reg_field = 0;
    const Operand *rmop = NULL;
    if (f->modrm == 1 || f->modrm == 3) {
        reg_field = ol->ops[reg_idx].reg->code;
        rmop = &ol->ops[rm_idx];
    } else if (f->modrm == 2) {
        reg_field = f->ext & 7;
        rmop = &ol->ops[rm_idx];
    } else if (f->modrm == 4) { /* /o：寄存器在操作码低 3 位 */
        /* 寄存器号来自**声明为 gpr 族**的那个操作数，不是恒取 ops[0]：
         * `xchg ax, gpr16` 的 ax 是固定寄存器（OPK_FIXREG），编码的是
         * 另一个操作数。单操作数 /o 形式（push/bswap/mov imm）不变。 */
        for (unsigned i = 0; i < f->nops; i++) {
            if (INSN_OP_DESCS[f->ops[i]].kind == OPK_GPATH) {
                opc_idx = (int)i;
                break;
            }
        }
        rmop = &ol->ops[opc_idx];
    } else if (f->modrm == 5) { /* /f：操作码固定，无 ModRM */
        rmop = NULL;
    }

    MemEnc me = {0};
    bool   use_me = false;
    if (rmop && rmop->kind == OP_MEM && !rmop->rip_rel) {
        if (!mem_analyze(a, rmop, &me, 0, op_access(a, rmop))) {
            return false;
        }
        use_me = true;
    }

    int  rex = 0;
    bool need = false;
    /* ADR-0177 D5：`{rex2}` 或 EGPR（r16–r31）时把 REX 前缀换成 APX REX2
     * （`D5 payload`）。匹配阶段已只放行 R2OK 形式，这里再复查一次，
     * 保证任何未来新增路径都不会把 EGPR 静默截成 r8。 */
    bool egpr = false;
    for (unsigned i = 0; i < (unsigned)ol->n; i++) {
        const Operand *op = &ol->ops[i];
        if (op->kind == OP_REG && op->reg && reg_is_gpr(op->reg) &&
            op->reg->code >= 16) {
            egpr = true;
        }
        /* ADR-0184 D3：内存基址/变址里的 EGPR 同样走 REX2（B4/X4）。 */
        if (op->kind == OP_MEM) {
            const RegDef *cand[2] = {op->base, op->index};
            for (int j = 0; j < 2; j++) {
                if (cand[j] && reg_is_gpr(cand[j]) &&
                    cand[j]->code >= 16) {
                    egpr = true;
                }
            }
        }
    }
    bool rex2 = a->enc_rex2 || egpr;
    if (rex2) {
        if (!f->r2ok) {
            diag_error_c_at("AS269", a->file, line, col,
                            "register use requires an APX REX2 form of '%s'",
                            d->mn);
            return false;
        }
        if (a->bits != 64) {
            diag_error_c_at("AS270", a->file, line, col,
                            "'{rex2}' requires 64-bit mode");
            return false;
        }
        /* REX2 与 REX 一样会夺走 ah/ch/dh/bh；即使没有 W/R/X/B 位也必须
         * 报错，不能发出语义已变的字节（ADR-0177 D5）。 */
        for (unsigned i = 0; i < (unsigned)ol->n; i++) {
            const Operand *op = &ol->ops[i];
            if (op->kind == OP_REG && op->reg && op->reg->high8) {
                diag_error_c_at("AS166", a->file, line, col,
                                "high-byte register '%s' cannot be used with "
                                "a REX prefix",
                                op->reg->name);
                return false;
            }
        }
    }
    /* REX.W 由操作数宽度给，但 idz 例外：它写的是**32 位目的寄存器**，
     * REX.W 一旦发出语义就变成「64 位目的 + 4 字节符号扩展立即数」
     * （ADR-0032 D1）。REX.B 仍按寄存器号发，`mov r8, 1` = `41 B8 …`。 */
    if (!build_rex(a, width == 8 && !f->d64 && f->imm != IMM_IDZ, reg_field,
                   rmop, use_me ? &me : NULL, ol->ops, (int)ol->n, line, col,
                   &rex, &need)) {
        return false;
    }

    /* 操作数尺寸前缀（ADR-0020 D1）：宽度不等于本模式默认尺寸时发
     * 0x66。N66 是描述符类指令的「宽度 2 也不发」豁免，语义见 ADR-0018。
     * REX2 与 REX 的先后也按 NASM：66 在 D5 之前（ADR-0177 §2）。 */
    if (!f->no66 && want_size_prefix(a, width)) {
        put8(b, 0x66);
    }
    if (rex2) {
        unsigned payload = 0;
        if (width == 8 && !f->d64 && f->imm != IMM_IDZ) {
            payload |= 0x08; /* W */
        }
        if (f->map != 0) {
            payload |= 0x80; /* M0：0F 映射（本批仅 add 的 map0，防御） */
        }
        if ((f->modrm == 1 || f->modrm == 3) && (reg_field & 8)) {
            payload |= 0x04; /* R3 */
        }
        if ((f->modrm == 1 || f->modrm == 3) && (reg_field & 16)) {
            payload |= 0x40; /* R4 */
        }
        if (rmop && rmop->kind == OP_REG && rmop->reg) {
            if (rmop->reg->code & 8) {
                payload |= 0x01; /* B3 */
            }
            if (rmop->reg->code & 16) {
                payload |= 0x10; /* B4 */
            }
        } else if (use_me) {
            /* 低 3 位在 ModRM/SIB，bit3/bit4 分别进 B3/X3 与 B4/X4
             * （ADR-0184 D2）。不能用 me.rex_b/rex_x：它们只表示
             * code >= 8，对 r16–r31 会把 bit3 误置成 1。 */
            const RegDef *mb = rmop ? rmop->base : NULL;
            const RegDef *mx = rmop ? rmop->index : NULL;
            if (mb && (mb->code & 8)) {
                payload |= 0x01; /* B3 */
            }
            if (mx && (mx->code & 8)) {
                payload |= 0x02; /* X3 */
            }
            if (mb && (mb->code & 16)) {
                payload |= 0x10; /* B4 */
            }
            if (mx && (mx->code & 16)) {
                payload |= 0x20; /* X4 */
            }
        }
        put8(b, 0xD5);
        put8(b, payload);
    } else if (need) {
        put8(b, (unsigned)rex);
    }
    if (f->map == 1 && !rex2) {
        put8(b, 0x0F);
    }
    unsigned opc = f->opc;
    if (f->modrm == 4) {
        opc = (opc & ~7u) | (unsigned)(ol->ops[opc_idx].reg->code & 7);
    }
    put8(b, opc);

    if (f->modrm == 1 || f->modrm == 2 || f->modrm == 3) {
        if (!emit_modrm(a, b, rmop, reg_field, use_me ? &me : NULL, line,
                        col)) {
            return false;
        }
    }

    /* n1（隐式 1）：末尾操作数已经参与匹配与可选性判定，但它没有
     * 立即数字节——D0/D1 的操作码本身就是「移位 1 位」。 */
    if (f->imm && f->imm != IMM_N1) {
        const Operand *iop = &ol->ops[imm_idx];
        bool sym_imm = lang_fmt_is_obj(a->format) && iop->kind == OP_IMM &&
                       expr_has_symbol(a, iop->imm);
        if (sym_imm) {
            /* 仅 mov r64（B8 io）与 mov r32（B8 id）允许符号立即数，
             * 产生绝对重定位；其余指令一律拒绝（D7）。 */
            bool is_mov = strcasecmp(d->mn, "mov") == 0 ||
                          strcasecmp(d->mn, "movabs") == 0;
            bool allowed = is_mov && ((width == 8 && f->imm == 8) ||
                                      (width == 4 && f->imm == 5));
            if (!allowed) {
                diag_error_c_at("AS199", a->file, iop->line, iop->col,
                                "symbol reference is not allowed in the "
                                "immediate operand of '%s'",
                                d->mn);
                return false;
            }
            int len = width == 8 ? 8 : 4;
            if (a->pass == 2) {
                int64_t     field = 0;
                bool        has_reloc = false;
                const char *name = NULL;
                const char *wrt = NULL;
                int         sec_idx = -1;
                if (!eval_write(a, iop->imm, &field, &has_reloc, &name,
                                &sec_idx, REF_ACC_ADDR, false, &wrt)) {
                    return false;
                }
                uint32_t off = (uint32_t)(a->secs[a->cur].bytes.len + b->len);
                if (has_reloc && wrt) {
                    /* `wrt` 立即数（ADR-0090 D3、ADR-0092 D2–D6）：宽度由
                     * 指令形式决定，合法性统一交给 wrt_field。 */
                    uint32_t type   = 0;
                    int64_t  addend = 0;
                    if (!wrt_field(a, wrt, false, width, false, field, off,
                                   &type, &field, &addend, iop->line,
                                   iop->col)) {
                        return false;
                    }
                    if (!reloc_add(a, a->cur, off, type, name, sec_idx, addend,
                                   iop->line, iop->col)) {
                        return false;
                    }
                } else if (has_reloc) {
                    if (!reloc_add(a, a->cur, off,
                                   width == 8 ? LANG_R_X86_64_64
                                              : LANG_R_X86_64_32,
                                   name, sec_idx, field, iop->line,
                                   iop->col)) {
                        return false;
                    }
                } else if (!check_value(a, field, width * 8, false,
                                        iop->line, iop->col, d->mn)) {
                    /* 同节差消解为常量：与纯常量路径一样保持值域检查 */
                    return false;
                }
                put_le(b, (uint64_t)field, (unsigned)len);
            } else {
                put_le(b, 0, (unsigned)len);
            }
            return true;
        }
        int64_t        v;
        if (!eval_maybe_symbol(a, iop->imm, &v, REF_ACC_ADDR)) {
            return false;
        }
        /* 与 insn_imm_selectable 的 ADR-0031 D2 判据同源：64 位操作数的
         * 32 位立即数字段是符号扩展写入的，值必须能从 int32 往返。含符号
         * 引用的立即数在匹配阶段不判（值未知），由这里兜底。 */
        if (width == 8 && (f->imm == 5 || f->imm == 6 || f->imm == 7) &&
            (int64_t)(int32_t)v != v) {
            diag_error_c_at("AS200", a->file, iop->line, iop->col,
                            "value %" PRId64
                            " out of range for '%s': a 64-bit operand takes a "
                            "sign-extended 32-bit immediate",
                            v, d->mn);
            return false;
        }
        int  len = 0, bits = 0;
        bool sgn = false;
        bool skip_check = false;
        switch (f->imm) {
        case 1: /* ib */
            len = 1;
            bits = 8;
            break;
        case 2: /* ibu：1 字节且非负（移位计数） */
            len = 1;
            bits = 8;
            if (a->pass == 2 && v < 0) {
                diag_error_c_at("AS201", a->file, iop->line, iop->col,
                                "shift count %" PRId64 " out of range", v);
                return false;
            }
            break;
        case 3: /* ibs：符号扩展 imm8 短形式（83 /N、6A、6B） */
            len = 1;
            /* 值域不是 -128..127，而是「imm8 符号扩展可还原」（ADR-0025
             * D2）；判据与 insn_imm_selectable 同源，两趟结论一致。 */
            if (!imm8_ext_fits(v, imm_target_width(a, width))) {
                diag_error_c_at("AS023", a->file, iop->line, iop->col,
                                "value %" PRId64 " out of range for %s", v,
                                d->mn);
                return false;
            }
            skip_check = true;
            break;
        case 4: /* iw */
            len = 2;
            bits = 16;
            break;
        case 5: /* id */
            len = 4;
            bits = 32;
            break;
        case 6: /* is：有符号 32 位 */
            len = 4;
            bits = 32;
            sgn = true;
            break;
        case 7: /* iz：随操作数宽度（16 位或 32 位） */
            len = width == 2 ? 2 : 4;
            bits = width == 2 ? 16 : (width == 8 ? 32 : width * 8);
            /* 按位模式写入的字段：`0xFFFFFFFF` 与 `-1` 是同一串字节，
             * 长模式的 `68 imm32` 同样如此（ADR-0025 D3）。原先只有
             * width == 8 时放宽，`push 0x80000000` 因此被拒。 */
            sgn = false;
            break;
        case IMM_IDZ: /* idz：32 位字段、零扩展写入 32 位目的寄存器 */
            len = 4;
            bits = 32;
            sgn = false;
            break;
        default: /* io：操作数宽度（1/2/4/8 字节） */
            len = width;
            bits = width * 8;
            break;
        }
        if (!skip_check &&
            !check_value(a, v, bits, sgn, iop->line, iop->col, d->mn)) {
            return false;
        }
        put_le(b, (uint64_t)v, (unsigned)len);
    }
    return true;
}

/* 直接分支形式：第一趟记录布局，第二趟回填相对位移。短分支（rel8）
 * 在布局松弛放不下时由 branch_near 切换为近分支；目标 cpu 没有 386 的
 * `0F 8x` 时改为「短跳 + jmp rel16」展开（见 relax_step）。 */
static bool expr_refs_extern(const Asm *a, const LangExpr *e);

static bool emit_branch_form(Asm *a, SBuf *b, const InsnForm *f,
                             const InsnDef *d, OperandList *ol, int line,
                             int col) {
    bool is_call = f->br == 3;
    /* 只有 rel8 形式的分支：jcxz/loop 一族，以及代码写了 `short` 的
     * jmp/jcc。两者都不参与松弛、布局恒为 2 字节。 */
    bool short_only = f->br == 4 || (!is_call && ol->ops[0].br_dist == 1);
    /* `near` 是编码强制：锁定近分支形式，既不松弛也不记录。 */
    bool near_only = !is_call && (ol->ops[0].br_dist == 2);
    /* ia：指令级地址尺寸（ADR-0024 D5）。`E3` 数哪个计数寄存器由地址
     * 尺寸决定，与模式默认值不一致时要发 0x67（`bits 32` 的 `jcxz` =
     * `67 E3`）。这类形式没有内存操作数，语句级的 emit_addr_prefix
     * 恒不发 0x67，两处不会撞车；前缀写在操作码之前，与前缀组序一致。 */
    if (f->ia && f->ia != mode_addr_bits(a)) {
        /* 64 位模式只有 64 与 32 两种地址尺寸，`67 E3` 在那里是 jecxz；
         * 16 位之外的 `jrcxz` 同样无法用 0x67 拼出来。 */
        if (f->ia == 16 && a->bits == 64) {
            diag_error_c_at("AS202", a->file, line, col,
                            "instruction '%s' is not available in 64-bit mode",
                            d->mn);
            return false;
        }
        if (f->ia == 64 && a->bits != 64) {
            diag_error_c_at("AS203", a->file, line, col,
                            "instruction '%s' is only available in 64-bit mode",
                            d->mn);
            return false;
        }
        put8(b, 0x67);
    }
    /* ASM86 相位布局（ADR-0162 D3，仅 --compat asm86）：前向普通 `JMP`
     * 在第一趟固定占 3 字节；第二趟同 PROC 段内可缩成 `EB rel8 90`，跨
     * PROC 则用 `E9 rel16`。`branch_near` 的 3 专门表示这个相位槽（0/1/2
     * 仍是默认松弛的长度）。显式 `SHORT`/`NEAR` 不参与。 */
    const char *phase_name = NULL;
    bool        phase_force = false;
    /* 只对**普通**前向 `JMP` 做相位补长：显式 `SHORT`/`NEAR` 是源程序的
     * 明确要求，原 ROM 里 `JMP SHORT` 始终 2 字节、不补 `nop`。目标已经
     * 以标签或 EQU 的形式定义过时，第一趟就已知距离，不进入相位表。 */
    if (a->compat_asm86 && f->br == 1 && ol->ops[0].br_dist == 0 &&
        ol->ops[0].imm && ol->ops[0].imm->kind == LANG_EXPR_IDENT) {
        const char *nm = ol->ops[0].imm->u.text;
        int64_t     cv;
        if (asm86_epoch_find(a, nm) < 0 && !asm_equ_find(a, nm, &cv)) {
            phase_name = nm;
            phase_force = (a->pass == 1);
        }
    }
    int  bmode = (!is_call && a->branch_near) ? a->branch_near[a->cur_index] : 0;
    bool phase_slot = phase_force || bmode == 3;

    /* 布局模式：0 = rel8，1 = 近分支（rel16/rel32），2 = 展开
     * （`7x 03 E9 <rel16>`，仅 16 位模式且目标 cpu 无 386），
     * 3 = ASM86 相位槽（3 字节，第二趟再定形）。 */
    int mode = 1;
    if (phase_slot) {
        mode = 3;
    } else if (short_only) {
        mode = 0; /* 不参与松弛，布局恒为 2 字节 */
    } else if (near_only) {
        mode = 1; /* `near` 强制近分支，跳过松弛表 */
    } else if (!is_call && a->branch_near) {
        mode = a->branch_near[a->cur_index];
        if (mode == 2 && (a->bits != 16 || f->br != 2)) {
            /* 松弛只在「16 位模式 + 条件分支 + cpu 缺 i386」时选展开；
             * 其它组合真出现就退回近分支（`jmp` 的 rel16 是 8086 原生
             * 编码，没有展开形态）。 */
            mode = 1;
        }
    } else if (f->br == 2 && !cpu_has(a, CPU_FEAT_I386)) {
        /* 关掉松弛解析（--branch-relax none）时 jcc 只能走 386 的
         * `0F 8x`，在 8086/286 上是非法字节——宁可报错也不能静默产错码。 */
        diag_error_c_at("AS204", a->file, line, col,
                        "conditional branch on cpu '%s' needs branch relaxation: "
                        "'0F 8x' (Jcc rel16) requires 386 or later",
                        a->cpu_name);
        return false;
    }
    /* 近分支/调用的位移宽度随模式：16 位模式为 rel16，其余为 rel32；
     * 相位槽固定是 rel16 宽度（3 字节）。 */
    int rel = (mode == 0) ? 1 : (mode == 3 ? 2 : (a->bits == 16 ? 2 : 4));

    if (is_call) {
        put8(b, f->opc);
    } else if (f->br == 4) {
        /* BR.sjmp 只有一种操作码，登记在 opc（opc2 为 0）。注意判据是
         * f->br 而不是 short_only：`jmp short .l` 也走 rel8，但它的短
         * 操作码在 opc2（EB），用 opc 会发出近形式的 E9/F8+cc。 */
        put8(b, f->opc);
    } else if (mode == 0) {
        put8(b, f->opc2);
    } else if (mode == 2) {
        /* 展开形态：取反条件的短跳越过紧随的 jmp rel16（NASM 同形，
         * `je far` → `75 03 E9 <rel16>`）。短跳操作码与条件码同源，
         * 低位置 1 即取反；03 = E9 + rel16 的长度。 */
        put8(b, (unsigned)(f->opc2 ^ 0x01));
        put8(b, 0x03);
        put8(b, 0xE9);
    } else if (mode == 3) {
        /* ASM86 相位槽：第一趟只占 3 字节（E9 + 2），第二趟定形。 */
        if (a->pass == 1) {
            put8(b, 0xE9);
            put_le(b, 0, 2);
            if (phase_force) {
                if (a->n_phase == a->cap_phase) {
                    size_t ncap = a->cap_phase ? a->cap_phase * 2 : 8;
                    a->phase = (void *)xrealloc(
                        a->phase, ncap * sizeof *a->phase);
                    a->cap_phase = ncap;
                }
                a->phase[a->n_phase].stmt = a->cur_index;
                a->phase[a->n_phase].name =
                    lang_pool_intern(a->pool, phase_name, strlen(phase_name));
                a->phase[a->n_phase].epoch = a->proc_epoch;
                a->n_phase++;
            }
            return true;
        }
        /* 第二趟：目标是已定义的本地标签，先算短跳位移再定形。 */
        int64_t target;
        if (!asm_eval(a, ol->ops[0].imm, &target, REF_ACC_ADDR)) {
            return false;
        }
        uint64_t insn_addr = a->org_base + a->secs[a->cur].file_off +
                             a->secs[a->cur].bytes.len;
        int64_t  short_disp = target - (int64_t)(insn_addr + 2);
        if (value_fits(short_disp, 8, true)) {
            put8(b, f->opc2);
            put_le(b, (uint64_t)short_disp, 1);
            put8(b, 0x90); /* 补足近分支长度，保持第一趟的地址 */
            return true;
        }
        int64_t near_disp = target - (int64_t)(insn_addr + 3);
        if (!value_fits(near_disp, 16, true)) {
            diag_error_c_at("AS205", a->file, line, col,
                            "branch target out of range");
            return false;
        }
        put8(b, f->opc);
        put_le(b, (uint64_t)near_disp, 2);
        return true;
    } else {
        if (f->map == 1) {
            put8(b, 0x0F);
        }
        put8(b, f->opc);
    }

    int64_t disp = 0;
    if (a->pass == 2) {
        bool     has_sym = expr_has_symbol(a, ol->ops[0].imm);
        uint64_t insn_addr = a->org_base + a->secs[a->cur].file_off +
                             a->secs[a->cur].bytes.len;
        /* NASM 方言额外要求：**同节本地标签不产生重定位**，位移当场算出来。
         * tatum 默认方言把本地标签也交给链接器（本地标签同样发 PC32/PLT32），
         * 链接结果一致但 .text 字节不同——与 NASM 逐字节对拍时这是最大的一
         * 类差异。只在本方言内收敛，默认方言行为不动（ADR-0074 D3）。 */
        bool local_target = a->nasm && has_sym &&
                            !expr_refs_extern(a, ol->ops[0].imm);
        if (lang_fmt_is_obj(a->format) && rel == 4 && has_sym && !local_target) {
            /* 引用符号的 near 分支：交给链接器（PLT32，加数 = 字段值
             * − 4）；本地标签同样产生重定位，不在此消解。 */
            int64_t     field = 0;
            bool        has_reloc = false;
            const char *name = NULL;
            const char *wrt = NULL;
            int         sec_idx = -1;
            if (!eval_write(a, ol->ops[0].imm, &field, &has_reloc, &name,
                            &sec_idx, REF_ACC_ADDR, true, &wrt)) {
                return false;
            }
            if (has_reloc && wrt) {
                /* `call/jmp sym wrt ..*`：PC 相对 32 位（ADR-0090 D3、
                 * ADR-0092 D3–D4），加数 = 字段值 − 4；符号要求已在
                 * eval_write 收口。 */
                uint32_t type   = 0;
                int64_t  addend = 0;
                if (!wrt_field(a, wrt, true, 4, false, field, 0, &type, &field,
                               &addend, line, col)) {
                    return false;
                }
                disp = field;
                if (!reloc_add(a, a->cur,
                               (uint32_t)(a->secs[a->cur].bytes.len + b->len),
                               type, name, sec_idx, addend, line, col)) {
                    return false;
                }
            } else if (has_reloc) {
                disp = field;
                if (!reloc_add(a, a->cur,
                               (uint32_t)(a->secs[a->cur].bytes.len + b->len),
                               LANG_R_X86_64_PLT32, name, sec_idx, field - 4,
                               line, col)) {
                    return false;
                }
            } else {
                int64_t next = (int64_t)insn_addr + (int64_t)b->len + rel;
                disp = field - next;
                if (!value_fits(disp, 32, true)) {
                    diag_error_c_at("AS205", a->file, line, col,
                                    "branch target out of range");
                    return false;
                }
            }
        } else {
            int64_t target;
            if (!asm_eval(a, ol->ops[0].imm, &target, REF_ACC_ADDR)) {
                return false;
            }
            int64_t next = (int64_t)insn_addr + (int64_t)b->len + rel;
            disp = target - next;
            if (!value_fits(disp, rel * 8, true)) {
                diag_error_c_at("AS205", a->file, line, col,
                                "branch target out of range");
                return false;
            }
        }
    }
    put_le(b, (uint64_t)disp, rel);

    if (a->pass == 1 && a->collect_branches && !is_call && !short_only &&
        !near_only) {
        if (a->n_branches == a->cap_branches) {
            size_t ncap = a->cap_branches ? a->cap_branches * 2 : 8;
            a->branches = (BranchRec *)xrealloc(
                a->branches, ncap * sizeof *a->branches);
            a->cap_branches = ncap;
        }
        BranchRec *rec = &a->branches[a->n_branches++];
        rec->stmt = a->cur_index;
        rec->cc = f->br == 2 ? (int)(f->opc & 0x0F) : -1;
        rec->target = ol->ops[0].imm;
        ol->ops[0].imm = NULL; /* 所有权转移给 BranchRec */
        rec->sec = a->cur;
        rec->off = a->secs[a->cur].size;
        rec->size = (uint32_t)b->len;
        /* 判据取 cpu 能力而不是数据行的 feature：jcc 的 rel8 与 rel16 是
         * **同一行**的两种形态（BR.jcc:8x:7x），给行标 i386 会把 rel8
         * 也一起挡掉。展开只在 16 位模式下成立（rel16），而且只对条件
         * 分支有意义——`jmp` 的 rel16 是 8086 原生编码（E9），不需要
         * 也不需要「短跳 + jmp」这层。 */
        rec->expand = f->br == 2 && a->bits == 16 &&
                      !cpu_has(a, CPU_FEAT_I386);
    }
    return true;
}

/* 形式的有效向量长度：0 = 128 位，1 = 256 位，2 = 512 位。
 * f->l 固定（如标量形式的 L0）时直接采用，否则按第一个源/目的
 * 向量寄存器宽度推导，推导不出来时按 128 位。发射与 AVX512VL
 * 门控共用本函数，避免两处推导漂移。 */
static int form_ll(const InsnForm *f, const OperandList *ol, int vw) {
    if (f->l != 0xFF) {
        return f->l;
    }
    const Operand *lref = &ol->ops[f->store ? f->nops - 1 - f->ib : 0];
    int w0 = vw ? vw
                : (lref->kind == OP_REG && is_vec_reg_any(lref)
                       ? lref->reg->width
                       : 0);
    return w0 == 64 ? 2 : (w0 == 32 ? 1 : 0);
}

/* 形式是否带 VSIB 内存操作数（gather/scatter）。VSIB 形式的 EVEX.V'
 * 被借去承载索引寄存器 bit4，因此 vvvv 必须是保留值，也没有零合并。 */
static bool form_is_vsib(const InsnForm *f) {
    for (int i = 0; i < (int)f->nops; i++) {
        if (INSN_OP_DESCS[f->ops[i]].idx_w) {
            return true;
        }
    }
    return false;
}

/* 发射形式末尾的立即数操作数：`+ib` 一个 imm8、`+ib2` 两个 imm8
 * （SSE4a 的 EXTRQ/INSERTQ 连续两个立即数）、`+id` 一个 imm32（XOP
 * 的 TBM bextr）。宽度取 f->ibw；多个立即数按操作数书写顺序发出。
 * kind=6 的 APX 算术立即数（ADR-0176）用 f->imm 区分语义：`ibs` 写
 * 1 字节并要求符号扩展可还原；`iz` 按操作数宽度写 2/4 字节。 */
static bool emit_trailing_imm(Asm *a, const InsnForm *f, OperandList *ol,
                              int gw, SBuf *b, const char *mn, int line,
                              int col) {
    if (f->imm == IMM_N1) {
        return true; /* 隐式 1：操作数参与匹配，但没有立即数字节 */
    }
    int first = (int)f->nops - (int)f->ib;
    int w = f->ibw ? (int)f->ibw : 1;
    for (int i = 0; i < (int)f->ib; i++) {
        int64_t         imm;
        const Operand *op = &ol->ops[first + i];
        if (f->imm == IMM_IBS) {
            if (!eval_maybe_symbol(a, op->imm, &imm, REF_ACC_ADDR)) {
                return false;
            }
            if (!imm8_ext_fits(imm, imm_target_width(a, gw))) {
                diag_error_c_at("AS023", a->file, op->line, op->col,
                                "value %" PRId64 " out of range for %s", imm,
                                mn);
                return false;
            }
            put8(b, (unsigned)imm);
            continue;
        }
        if (f->imm == IMM_IZ) {
            int bytes = imm_target_width(a, gw) == 2 ? 2 : 4;
            if (!eval_maybe_symbol(a, op->imm, &imm, REF_ACC_ADDR)) {
                return false;
            }
            if (gw == 8 && (int64_t)(int32_t)imm != imm) {
                diag_error_c_at("AS200", a->file, op->line, op->col,
                                "value %" PRId64 " out of range for '%s': a "
                                "64-bit operand takes a sign-extended 32-bit "
                                "immediate",
                                imm, mn);
                return false;
            }
            if (!check_value(a, imm, bytes == 2 ? 16 : 32, false, op->line,
                             op->col, mn)) {
                return false;
            }
            put_le(b, (uint64_t)imm, (unsigned)bytes);
            continue;
        }
        if (w == 4) {
            if (!xop_imm32_operand(a, op, mn, line, col, &imm)) {
                return false;
            }
        } else if (!sse_imm8_operand(a, op, line, col, &imm)) {
            return false;
        }
        put_le(b, (uint64_t)imm, w);
    }
    return true;
}

/* 发射匹配成功的形式。VEX 角色约定：/r 时 ModRM.reg=第一操作数，
 * /N 时 ModRM.reg=N；/s 时 ModRM.reg=最后一个非立即数操作数、
 * ModRM.rm=第一操作数；/n 时无 ModRM（零操作数形式）。NDS/NDD 时
 * vvvv=第二/第一操作数，NDS3 时 vvvv=第三操作数且 ModRM.rm 前移到
 * 第二操作数（BMI2 的 BZHI/SARX/SHLX/SHRX 形状）；否则 vvvv 为保留值。
 * kind=2 直接发射固定字节序列，kind=3 交由 emit_x87_form，kind=4 交由
 * emit_gpr_form，kind=7 交由 emit_far_form，kind=8 交由 emit_moffs_form。 */
/* 远指针立即跳转（FAR.<opc>）：opcode + off + seg16。
 * 偏移宽度随模式（bits 16 两字节、bits 32 四字节），段恒两字节
 * （ADR-0024 §8.2）。段必须是常量（语法层已拒符号），偏移可以是含符号的
 * 表达式——求值为绝对地址，两趟定长，越界在第二趟报（ADR-0027 D1/D4）。 */
static bool emit_far_form(Asm *a, SBuf *b, const InsnForm *f,
                          const OperandList *ol) {
    const Operand *op = &ol->ops[0];
    /* 源码写法是 <segment>:<offset>，编码顺序是偏移在前、段在后。 */
    LangExpr      *exprs[2] = {op->fp_off, op->fp_seg};
    static const char *const what[2] = {"offset", "segment"};
    const int off_w = a->bits == 16 ? 2 : 4;

    put8(b, f->opc);
    for (int k = 0; k < 2; k++) {
        int64_t v = 0;
        if (!eval_maybe_symbol(a, exprs[k], &v, REF_ACC_ADDR)) {
            return false;
        }
        int bytes = k == 0 ? off_w : 2;
        if (bytes == 2 && (v < 0 || v > 0xFFFF)) {
            diag_error_c_at("AS206", a->file, op->line, op->col,
                            "far pointer %s out of 16-bit range (0..0xFFFF)",
                            what[k]);
            return false;
        }
        if (bytes == 4 && (v < 0 || v > 0xFFFFFFFFLL)) {
            diag_error_c_at("AS207", a->file, op->line, op->col,
                            "far pointer %s out of 32-bit range "
                            "(0..0xFFFFFFFF)",
                            what[k]);
            return false;
        }
        put_le(b, (uint64_t)v, bytes);
    }
    return true;
}

/* 绝对地址内存形式（MOFFS.<opc>）：操作码 + 偏移（小端）。
 * 段超越前缀已由 enc_insn_db 在调用前发射（`mov ax, es:[0x1234]` =
 * 26 A1 34 12）。偏移宽度随模式：bits 16 两字节、bits 32 四字节
 * （ADR-0024 §8.1）；bits 64 的行带 n64，在匹配阶段已被排除。
 * 偏移可以为符号：第一趟 eval_maybe_symbol 取 0 定长，第二趟求真值并
 * 检查值域，因此两趟长度一致。值域检查失败时报错而不是回退 ModRM
 * ——绝对地址形式的值域是编码的硬边界（ADR-0016 D3）。
 * 0x66 由 want_size_prefix() 单点判定（ADR-0020 D1）：`moffs16`
 * 在 bits 32 得 `66`、`moffs32` 在 bits 16 也得 `66`。 */
static bool emit_moffs_form(Asm *a, SBuf *b, const InsnForm *f,
                            const OperandList *ol) {
    const Operand *op = NULL;
    const int      off_w = a->bits == 16 ? 2 : 4;
    int            mem_w = 0;

    for (int i = 0; i < (int)ol->n; i++) {
        if (ol->ops[i].kind == OP_MEM) {
            op = &ol->ops[i];
            mem_w = INSN_OP_DESCS[f->ops[i]].mem_w;
            break;
        }
    }
    if (!op || !op->disp) {
        diag_error_c_at("AS208", a->file, ol->ops[0].line, ol->ops[0].col,
                        "absolute address form requires a constant offset");
        return false;
    }
    int64_t     v = 0;
    bool        has_reloc = false;
    const char *rname = NULL;
    const char *wrt = NULL;
    int         rsec = -1;
    if (lang_fmt_is_obj(a->format) && a->pass == 2 && expr_has_symbol(a, op->disp)) {
        /* 对象格式下绝对地址可以直接指向符号（`mov eax,[g]` 在 bits 32
         * 命中 A1，32 位模式没有 RIP-relative，ADR-0048 D3）。常量部分
         * 写进偏移字段，符号由重定位补齐——与 `dd g` 同口径。 */
        if (!eval_write(a, op->disp, &v, &has_reloc, &rname, &rsec,
                        op_access(a, op), false, &wrt)) {
            return false;
        }
    } else if (!eval_maybe_symbol(a, op->disp, &v, op_access(a, op))) {
        return false;
    }
    if (want_size_prefix(a, mem_w)) {
        put8(b, 0x66);
    }
    put8(b, f->opc);
    /* 偏移字段在节内的起点：此刻 b 里已有前缀与操作码。 */
    uint32_t roff = (uint32_t)(a->secs[a->cur].bytes.len + b->len);
    uint32_t rtype = 0;
    int64_t  raddend = v;
    if (has_reloc && wrt) {
        /* `wrt` 的绝对地址字段（ADR-0090 D3、ADR-0092 D2–D6）：宽度由
         * 地址尺寸决定，合法性统一交给 wrt_field。 */
        if (!wrt_field(a, wrt, false, off_w, false, v, roff, &rtype, &v,
                       &raddend, op->line, op->col)) {
            return false;
        }
    } else if (has_reloc) {
        rtype = reloc_type_for_width(off_w);
    }
    if (!disp_fits(v, off_w * 8)) {
        diag_error_c_at("AS209", a->file, op->line, op->col,
                        "offset %" PRId64 " out of range for the %d-bit "
                        "absolute address form",
                        v, off_w * 8);
        return false;
    }
    put_le(b, (uint64_t)v, off_w);
    if (has_reloc) {
        if (!reloc_add(a, a->cur, roff, rtype, rname, rsec, raddend,
                       op->line, op->col)) {
            return false;
        }
    }
    return true;
}

/* 双立即数形式（ENTER.<opc>）：操作码 + 16 位立即数 + 8 位立即数。
 * `enter imm16, imm8`（C8 iw ib）——帧大小与嵌套层数。两个立即数的
 * 宽度由编码形状隐含，不由签名表达（ADR-0019 D2）。
 * 帧大小允许符号引用：第一趟 eval_maybe_symbol 取 0 定长、第二趟求真
 * 值并检查值域，两趟恒为 3 字节（与 emit_moffs_form 同构）。嵌套层数
 * 走 sse_imm8_operand：拒绝符号引用、值域 0..255。
 * 越界报错而不像 NASM 那样 warning + 截断——截断属静默错码（D3）。 */
static bool emit_enter_form(Asm *a, SBuf *b, const InsnForm *f,
                            const OperandList *ol) {
    const Operand *frame = &ol->ops[0];
    int64_t        v     = 0;
    int64_t        level = 0;

    if (!eval_maybe_symbol(a, frame->imm, &v, REF_ACC_ADDR)) {
        return false;
    }
    if (v < -0x8000 || v > 0xFFFF) {
        diag_error_c_at("AS210", a->file, frame->line, frame->col,
                        "frame size %" PRId64 " out of range for the 16-bit "
                        "immediate", v);
        return false;
    }
    if (!sse_imm8_operand(a, &ol->ops[1], ol->ops[1].line, ol->ops[1].col,
                          &level)) {
        return false;
    }
    put8(b, f->opc);
    put_le(b, (uint64_t)(v & 0xFFFF), 2);
    put8(b, (unsigned)level);
    return true;
}

/* APX REX2（ADR-0171 D3 / ADR-0172 D3）：`D5 <payload> <base|reg3>`。
 * payload 的 bit3 是 W（恒 1），bit0 是寄存器号的 bit3，bit4 是 R'，
 * 即寄存器号的 bit4——EGPR 批次起放开到 R16–R31（`18/19`）。 */
static bool emit_rex2_form(SBuf *b, const InsnForm *f,
                           const OperandList *ol) {
    if (ol->n != 1 || ol->ops[0].kind != OP_REG || !ol->ops[0].reg) {
        return false;
    }
    int code = ol->ops[0].reg->code;
    if (code < 0 || code > 31) {
        return false;
    }
    put8(b, 0xD5);
    put8(b, (unsigned)(0x08 | ((code >> 3) & 1) | ((code >> 4) & 1) << 4));
    put8(b, (unsigned)(f->opc | (code & 7)));
    return true;
}

static bool emit_insn_form(Asm *a, const InsnDef *d, const InsnForm *f,
                           OperandList *ol, int vw, int gw, SBuf *b, int line,
                           int col) {
    /* 当前指令的操作数表与访问串（ADR-0065 D4）：内存操作数的位移在
     * `mem_analyze()` 里求值，那里只有操作数指针，靠这里记下的表还原
     * 序号；`asm_stmt_inner()` 每条语句开头清空。 */
    a->cur_ol = ol;
    a->cur_acc = f->acc;
    /* ASM86 前向 `OFFSET` 相位（TC-222 后续）：`MOV <非 AX 寄存器>,
     * OFFSET <前向标签>` 后多写一个 `nop`。1981 BIOS 的
     * `MOV SI,OFFSET J17` 与 1982 BIOS 的 `MOV SI/DI/BP/SP,OFFSET …`
     * 都有该字节；`MOV AX,OFFSET D11` 与内存目的 `MOV var,OFFSET …`
     * 没有。判据用 `MOV r16,imm16` 的操作码段 B8–BF，不比对助记符。 */
    if (a->compat_asm86 && a->pass == 1 && f->opc >= 0xB8 &&
        f->opc <= 0xBF && ol->n == 2 && ol->ops[0].kind == OP_REG &&
        ol->ops[0].reg && ol->ops[0].reg->code != 0 &&
        ol->ops[1].kind == OP_IMM &&
        asm86_expr_forward_offset(a, ol->ops[1].imm)) {
        a->nop_after = 1;
    }
    /* n64：16/32 位合法、64 位拒绝。原本只属于 FIXED（push/pop 段寄存器
     * 的单字节形式 06/07/0E/16/17/1E/1F），ADR-0020 D3 把它扩到 GPR
     * 形式——`push eax`/`jmp eax` 的 32 位行在 64 位模式不可编码
     * （`50` 在那里是 `push rax`，静默编错）。判据用 bits == 64 而不是
     * 「列出 16 与 32」，因为 64 位是唯一让这些形式非法的模式；
     * bits 32 落地后这些行天然放行，不必再改这里。 */
    if (f->n64 && a->bits == 64) {
        diag_error_c_at("AS202", a->file, line, col,
                        "instruction '%s' is not available in 64-bit mode",
                        d->mn);
        return false;
    }
    /* `far` 只能落在接受远指针的操作数上（mfar/mfarld 与 ptr1616）。
     * 少了这条检查，`mov far word [bx], ax` 与 `jmp far dword [bx]` 会把
     * far 丢掉、静默编成近传送/近跳转（ADR-0020）。 */
    for (unsigned i = 0; i < (unsigned)ol->n; i++) {
        if (!ol->ops[i].far) {
            continue;
        }
        const InsnOpDesc *od = &INSN_OP_DESCS[f->ops[i]];
        if (od->kind == OPK_FARPTR ||
            (od->flags & (OPF_FAR | OPF_FAR_OK))) {
            continue;
        }
        diag_error_c_at("AS211", a->file, ol->ops[i].line, ol->ops[i].col,
                        "'far' is only valid for far pointer operands; "
                        "'%s' has no far form for this operand",
                        d->mn);
        return false;
    }
    /* 16/32 位模式没有 REX：编号 ≥ 8 的寄存器（r8–r15、xmm8–xmm15、zmm16+…）
     * 与必须 REX 的低 8 位（spl/bpl/sil/dil）在那个模式下不可编码。
     *
     * 校验放在这里而不是 `build_rex`：那是唯一的形式发射入口，GPR / SSE /
     * MMX / AVX / x87 / FIXED 全都经过；而 `build_rex` 只有 GPR 路径调用，
     * 且调用点传的操作数个数不一致（1 或 0），SSE 形式的 reg 字段因此完全
     * 没被校验——`bits 32` 的 `pmovmskb r12d, xmm0` 静默编出 `66 0F D7 E0`
     * （R12D 当 ESP），产物是有效机器码、只是操作数换了人（ADR-0041）。 */
    if (a->bits != 64) {
        for (unsigned i = 0; i < (unsigned)ol->n; i++) {
            const Operand *op = &ol->ops[i];
            if (op->kind != OP_REG) {
                continue;
            }
            if (op->reg->code >= 8 || op->reg->force_rex) {
                diag_error_c_at("AS212", a->file, op->line, op->col,
                                "register '%s' is not available in %d-bit mode",
                                op->reg->name, a->bits);
                return false;
            }
        }
    }
    /* kind=1 的 ia（ADR-0126）：操作数即地址的 umonitor / movdir64b /
     * enqcmd(s) 由数据行的 A16/A32/A64 指定地址尺寸。
     *   ① 16 位地址在长模式不可用，64 位地址在 16/32 位模式不可用
     *      （与 BR 的 ia 同口径，AS202/AS203）。
     *   ② 有内存操作数时，地址寄存器宽度必须等于 ia——否则 ModRM 的
     *      同一个编码在 67 前后会解出不同基址（NASM 在 bits 16 的
     *      `movdir64b eax, [bx]` 就编成了 [edi]，本仓用 AS258 拒绝）。
     *   ③ 没有内存操作数（umonitor）时，ia 与模式默认不同就在指令体
     *      首部补 0x67；有内存操作数时语句级 emit_addr_prefix 已按
     *      地址寄存器宽度发过，两处不会重复。 */
    if (f->kind == 1 && f->ia) {
        bool has_mem = false;

        if (f->ia == 16 && a->bits == 64) {
            diag_error_c_at("AS202", a->file, line, col,
                            "instruction '%s' is not available in 64-bit mode",
                            d->mn);
            return false;
        }
        if (f->ia == 64 && a->bits != 64) {
            diag_error_c_at("AS203", a->file, line, col,
                            "instruction '%s' is only available in 64-bit mode",
                            d->mn);
            return false;
        }
        for (unsigned i = 0; i < (unsigned)ol->n; i++) {
            const Operand *op = &ol->ops[i];
            if (op->kind != OP_MEM) {
                continue;
            }
            has_mem = true;
            int abits = mem_addr_bits(a, op);
            if (abits != f->ia) {
                const char *rn = ol->ops[0].reg ? ol->ops[0].reg->name : "?";
                diag_error_c_at("AS258", a->file, op->line, op->col,
                                "'%s' with '%s' requires %d-bit address "
                                "operands, but the memory operand uses "
                                "%d-bit addressing",
                                d->mn, rn, f->ia, abits);
                return false;
            }
        }
        if (!has_mem && f->ia != mode_addr_bits(a)) {
            if (width_needs_i386(a, f->ia / 8)) {
                diag_error_c_at("AS230", a->file, line, col,
                                "32-bit addressing requires 80386 or later");
                return false;
            }
            put8(b, 0x67);
        }
    }
    if (f->kind == 7) {
        return emit_far_form(a, b, f, ol);
    }
    if (f->kind == 8) {
        return emit_moffs_form(a, b, f, ol);
    }
    if (f->kind == 9) {
        return emit_enter_form(a, b, f, ol);
    }
    if (f->kind == 12) {
        return emit_rex2_form(b, f, ol);
    }
    if (f->kind == 2) {
        /* FIXED：忽略操作数（如 ax），按序发射固定字节。
         * o16/o32 是操作数大小限定：o16 形式在默认 32/64 位操作数的
         * 模式下需要 0x66，o32 形式在默认 16 位操作数的模式下需要。 */
        if (f->only64 && a->bits != 64) {
            diag_error_c_at("AS203", a->file, line, col,
                            "instruction '%s' is only available in 64-bit mode",
                            d->mn);
            return false;
        }
        /* n64 已提到函数入口统一判定（ADR-0020 D3）。 */
        if (f->op16 && a->bits != 16) {
            put8(b, 0x66);
        }
        if (f->op32 && a->bits == 16) {
            put8(b, 0x66);
        }
        if (a->enc_rex2) {
            /* ADR-0186：R2OK FIXED 的 REX2 前缀替换。payload 的 M0 位表示
             * 0x0F 映射；固定字节里不再出现 0F。匹配过滤已保证只有 r2ok
             * 形式能走到这里。`66`（若有）已在上面发出，仍在 D5 之前。 */
            unsigned skip = (f->nfix > 0 && f->fix[0] == 0x0F) ? 1u : 0u;
            put8(b, 0xD5);
            put8(b, skip ? 0x80u : 0x00u);
            for (unsigned i = skip; i < f->nfix; i++) {
                put8(b, f->fix[i]);
            }
            return true;
        }
        for (unsigned i = 0; i < f->nfix; i++) {
            put8(b, f->fix[i]);
        }
        return true;
    }
    if (f->kind == 3) {
        return emit_x87_form(a, b, f, ol, line, col);
    }
    if (f->kind == 4) {
        return emit_gpr_form(a, b, d, f, ol, gw, line, col);
    }
    if (f->kind == 5) {
        return emit_branch_form(a, b, f, d, ol, line, col);
    }
    if (f->nops == 0 && !f->r0) {
        /* /n：无 ModRM，直接发射前缀与操作码。 */
        if (f->kind == 11) {
            emit_xop_prefix(b, f->map, f->pp, f->w != 0, f->l, 0, false,
                            false, false);
        } else {
            emit_vex_prefix(b, f->map, f->pp, f->w != 0, f->l, 0, false,
                            false, false);
        }
        put8(b, f->opc);
        return true;
    }
    if (f->r0) {
        /* R0（ADR-0159 D4）：ModRM 固定 mod=11、rm=0。tilezero 的
         * reg=op0；tilerelease 没有操作数，reg=0（ModRM=C0）。 */
        int l = form_ll(f, ol, vw);
        int reg_field = 0;
        if (f->nops > 0) {
            if (ol->ops[0].kind != OP_REG || !ol->ops[0].reg) {
                return false;
            }
            reg_field = ol->ops[0].reg->code;
            if (reg_field < 0 || reg_field > 7) {
                diag_error_c_at("AS187", a->file, line, col,
                                "invalid VEX register encoding");
                return false;
            }
        }
        emit_vex_prefix(b, f->map, f->pp, f->w != 0, l, 0, false, false,
                        false);
        put8(b, f->opc);
        put8(b, (unsigned)(0xC0 | (reg_field << 3)));
        return true;
    }

    int last = f->nops - 1 - f->ib;
    /* 末尾的 cl（移位计数）不占 ModRM：rm 向前挪一格。与
     * emit_gpr_form 的 modrm == 2 判定和生成器的「跳过 imm/cl」同口径。 */
    int rm_last = last;
    if (!f->store && rm_last >= 0 &&
        (int)f->ops[rm_last] == (int)INSN_OP_CL) {
        rm_last--;
    }
    /* NDS3：第三操作数进 vvvv，ModRM.rm 因此从末尾前移到第二操作数。
     * is4：W 位选操作数顺序——W0 时 rm=第三、第四进 imm8[7:4]；W1 时相反。 */
    int is4_idx = -1;
    int rm_idx;
    if (f->store) {
        rm_idx = 0;
    } else if (f->is4) {
        rm_idx = f->w ? last : last - 1;
        is4_idx = f->w ? last - 1 : last;
    } else {
        /* NDS3 与 NDM 都把 ModRM.rm 从「末位」前移一格：前者末位进
         * vvvv，后者末位进 ModRM.reg（ADR-0175 D1/D2）。 */
        rm_idx = (f->role == 3 || f->role == 5) ? last - 1 : rm_last;
    }
    /* NDD3（role 4）：vvvv = op0、reg = op1、rm = op2；
     * NDM  （role 5）：vvvv = op0、rm = op1、reg = op2。 */
    int reg_idx = f->store            ? last
                  : f->role == 4      ? 1
                  : f->role == 5      ? last
                                      : 0;

    int l = form_ll(f, ol, vw);
    int vvvv = f->role == 1 ? ol->ops[1].reg->code
               : (f->role == 2 || f->role == 4 || f->role == 5)
                   ? ol->ops[0].reg->code
               : f->role == 3 ? ol->ops[2].reg->code
                              : 0;
    int reg_field = f->store ? ol->ops[reg_idx].reg->code
                    : f->ext == 0xFF ? ol->ops[reg_idx].reg->code
                                     : f->ext;

    const Operand *rm = &ol->ops[rm_idx];
    int rm_type = f->ops[rm_idx];
    const InsnOpDesc *rmd = &INSN_OP_DESCS[rm_type];
    int rm_mem_w = rmd->mem_w < 0 ? 0 : rmd->mem_w;
    int rm_vec_w = 0;
    if (rmd->flags & (OPF_VEC | OPF_VEC_ANY)) {
        int rw = rmd->reg_w;
        rm_vec_w = rw == 0 ? (vw ? vw : (l == 0 ? 16 : (l == 1 ? 32 : 64)))
                           : rw;
    }
    unsigned char opc[1] = {f->opc};

    if (f->kind == 10) {
        /* 3DNow!：`0F 0F /r` 之后跟一个**固定**后缀字节（指令身份），
         * 它排在 ModRM/SIB/disp **之后**，所以既不能走 +ib（那是操作数），
         * 也不能走 emit_trailing_imm（它从操作数取值）。`0F 0F` 就是
         * 「0F 转义 + 操作码 0F」，因此 ModRM 发射直接复用 SSE 那条路径，
         * 这里只补后缀一个字节。REX 不会发射（mm 只有 0–7），0x66 也不会
         * 发射（pp=NP）。ADR-0043。 */
        if (!emit_legacy_modrm(a, b, 1, 0, false, reg_field, 0x0F, rm,
                               (rmd->flags & (OPF_VEC | OPF_VEC_ANY)) != 0,
                               rmd->kind == OPK_MMX, rm_vec_w, rm_mem_w,
                               d->mn, line, col)) {
            return false;
        }
        put8(b, f->suffix);
        return true;
    }

    if (f->kind == 1) {
        /* 传统 SSE 形式：reg/rm 角色与 VEX 的 /r、/N、/s 相同。 */
        if (!emit_legacy_modrm(a, b, f->map, f->pp, f->w != 0, reg_field,
                               f->opc, rm,
                               (rmd->flags & (OPF_VEC | OPF_VEC_ANY)) != 0,
                               rmd->kind == OPK_MMX, rm_vec_w, rm_mem_w,
                               d->mn, line, col)) {
            return false;
        }
        return emit_trailing_imm(a, f, ol, gw, b, d->mn, line, col);
    }

    if (f->kind == 6) {
        /* EVEX 形式：LL 随 l（0/1/2）；{k}/{z} 装饰符只允许出现在
         * 目标操作数上（Intel 约定），内存 disp8 按元组 N 压缩。 */
        /* 部分 EVEX 形式（VPMOVM2* / VPMOV*2M / VCOMIS* / VCVT*2SI）
         * 不支持掩码，EVEX.aaa 等字段必须为保留值；数据行以 NM 标志
         * 声明。NM 只管掩码与广播，舍入/SAE 另由 ER/SAE 单独授权——
         * VCOMISS 与 VCVTSI2SS 都是「无掩码但可 {sae}/{rn-sae}」的
         * 组合，两者不能合成一个开关。 */
        if (f->nomask) {
            for (int i = 0; i < (int)ol->n; i++) {
                if (ol->ops[i].mask || ol->ops[i].zeroing ||
                    ol->ops[i].bcst) {
                    diag_error_c_at("AS213",
                                    a->file, ol->ops[i].line, ol->ops[i].col,
                                    "instruction '%s' does not accept mask "
                                    "or broadcast decorators",
                                    d->mn);
                    return false;
                }
            }
        }
        /* vvvv 源必须是向量寄存器。掩码指令是 VEX 编码（k 源走 VEX
         * 路径），EVEX 形式不把掩码寄存器放在 vvvv。 */
        if (f->role >= 1 && f->role <= 5) {
            int vsrc = f->role == 3 ? 2 : (f->role == 1 ? 1 : 0);
            if (ol->ops[vsrc].kind != OP_REG ||
                (!is_vec_reg_any(&ol->ops[vsrc]) &&
                 !reg_is_gpr(ol->ops[vsrc].reg))) {
                diag_error_c_at("AS214",
                                a->file, ol->ops[vsrc].line, ol->ops[vsrc].col,
                                "VVVV source of '%s' must be an xmm, ymm or "
                                "zmm register",
                                d->mn);
                return false;
            }
        }
        /* 目的操作数：/s 存储形式的目的在 ModRM.rm（第一操作数），
         * 其余形式在 ModRM.reg（第一操作数）。{k}/{z} 只允许挂在
         * 目的上。 */
        int dest_idx = f->store  ? rm_idx
                       : (f->role == 2 || f->role == 4 || f->role == 5)
                           ? 0
                           : reg_idx;
        /* 掩码目的（比较/测试类）：{z} 无意义，与 NASM 一致拒绝。 */
        if (ol->ops[dest_idx].kind == OP_REG &&
            ol->ops[dest_idx].reg->width == 0 &&
            !ol->ops[dest_idx].reg->mmx &&
            ol->ops[dest_idx].zeroing) {
            diag_error_c_at("AS215", a->file, ol->ops[dest_idx].line,
                            ol->ops[dest_idx].col,
                            "'{z}' is not valid with a mask destination");
            return false;
        }
        /* `{nf}`（ADR-0174）：APX 的 No Flags 落在 EVEX.aaa 的 bit2，
         * 低两位仍是掩码位、必须为 0（NM 已保证操作数上不会挂掩码）。 */
        int  mask = a->enc_nf ? 4 : 0;
        bool z = false;
        for (int i = 0; i < (int)ol->n; i++) {
            if (ol->ops[i].mask || ol->ops[i].zeroing) {
                if (i != dest_idx) {
                    diag_error_c_at("AS216",
                                    a->file, ol->ops[i].line, ol->ops[i].col,
                                    "mask decorator is only allowed on the "
                                    "destination operand");
                    return false;
                }
                /* 零合并只对寄存器目的有效（内存目的写回无零合并
                 * 语义），与 NASM 一致拒绝。 */
                if (ol->ops[i].zeroing && ol->ops[i].kind == OP_MEM) {
                    diag_error_c_at("AS217",
                                    a->file, ol->ops[i].line, ol->ops[i].col,
                                    "'{z}' is not valid with a memory "
                                    "destination");
                    return false;
                }
                mask = ol->ops[i].mask;
                z = ol->ops[i].zeroing;
            }
        }
        /* 装饰符位置：舍入/SAE 只允许「被舍入的数据操作数」，广播只允许
         * ModRM.rm 的内存操作数。挂错位置的装饰符不能静默忽略（NASM
         * 同样拒绝）。
         *
         * 舍入位的两个候选：一般形式是目的（ModRM.reg），存储形式（/s）
         * 的目的在 rm、被转换的数据源在 ModRM.reg——VCVTPS2PH 就属后者：
         * NASM 要求把 {sae} 写成 imm8 之前的独立组，解析期摘下来后只能
         * 落到目的位上，若只认目的位就会把 b 位静默丢掉。取值时以
         * reg 位优先（存储形式的舍入语义确实作用在该操作数上）。 */
        int rnd_idx = ol->ops[reg_idx].rc ? reg_idx : dest_idx;
        for (int i = 0; i < (int)ol->n; i++) {
            if (ol->ops[i].rc && i != dest_idx && i != reg_idx) {
                diag_error_c_at("AS218", a->file, ol->ops[i].line, ol->ops[i].col,
                                "rounding decorator is only allowed on the "
                                "destination operand");
                return false;
            }
            if (ol->ops[i].bcst && i != rm_idx) {
                diag_error_c_at("AS219", a->file, ol->ops[i].line, ol->ops[i].col,
                                "broadcast decorator is only allowed on the "
                                "source operand");
                return false;
            }
        }
        if (form_is_vsib(f)) {
            /* gather/scatter：VVVV 是保留值（EVEX.V' 已借给索引 bit4），
             * 且没有零合并语义（SDM 无 z 行为，NASM 报 unsupported
             * mode decorator）。 */
            if (f->role != 0) {
                diag_error_c_at("AS220", a->file, line, col,
                                "'%s' uses VSIB and has no vvvv source", d->mn);
                return false;
            }
            if (z) {
                diag_error_c_at("AS221", a->file, line, col,
                                "'{z}' is not valid with '%s'", d->mn);
                return false;
            }
        }
        /* 舍入/SAE 装饰符：权限由数据行声明（`ER`/`SAE`），不按 LL
         * 猜。规则三条：
         *   1. `{rn,rd,ru,rz}-sae` 要求形式标了 ER；裸 `{sae}` 要求标了
         *      SAE——两者不是一回事（VMAXSS 只接受 `{sae}`，VADDSS 只
         *      接受带舍入模式的形式，VRANGESS 两者都不接受）。
         *   2. 打包形式只有 512 位能把舍入模式编码进 LL；128/256 位
         *      没有空间（NASM：unsupported mode decorator）。
         *   3. 源必须是寄存器——EVEX.b 已被舍入占用，不能再表示广播
         *      （NASM：embedded rounding is available only with
         *      register-register operations）。存储形式被转换的数据在
         *      ModRM.reg，而 rm 侧是目的内存，判据因此按 rnd_idx
         *      指向的操作数取，不能一律看 rm。 */
        int     rcv = ol->ops[rnd_idx].rc;
        Operand *rnd_op = &ol->ops[rnd_idx];
        if (rcv) {
            bool er = rcv >= 1 && rcv <= 4;
            if (er && !f->er) {
                diag_error_c_at("AS222", a->file, rnd_op->line, rnd_op->col,
                                "'%s' does not accept embedded rounding", d->mn);
                return false;
            }
            if (!er && !f->sae) {
                diag_error_c_at("AS223", a->file, rnd_op->line, rnd_op->col,
                                "'%s' does not accept a bare '{sae}'", d->mn);
                return false;
            }
            if (!f->lig && l != 2) {
                diag_error_c_at("AS224", a->file, rnd_op->line, rnd_op->col,
                                "embedded rounding of '%s' requires a 512-bit "
                                "or scalar form",
                                d->mn);
                return false;
            }
            if ((f->store ? &ol->ops[reg_idx] : rm)->kind == OP_MEM) {
                diag_error_c_at("AS225", a->file, rnd_op->line, rnd_op->col,
                                "embedded rounding of '%s' is available only "
                                "with a register source",
                                d->mn);
                return false;
            }
            /* 内存目的与舍入/SAE 不相容：EVEX.b 落在内存操作数上表示广播，
             * 而存储形式的目的正在 rm 侧。NASM 会接受这类写法，但它的
             * disp8 刻度取自 disp8.h 里标着「XXX: consider RC/SAE here?!」
             * 的未处理分支（清 RC 时把 LL 一并清成 0，HVM 的 N 从 32 掉到
             * 8），iced-x86 则直接把该编码判为非法。两侧都没有可信字节，
             * 故明确拒绝（比 NASM 严格）。 */
            if (ol->ops[dest_idx].kind == OP_MEM) {
                diag_error_c_at("AS226", a->file, rnd_op->line, rnd_op->col,
                                "embedded rounding of '%s' is not valid with a "
                                "memory destination",
                                d->mn);
                return false;
            }
        }
        if (rm->bcst && !f->bcst) {
            /* {1toN}：N × 元素字节数必须等于形式向量宽度。半宽转换的
             * 广播行源宽度≠向量宽度，校验公式不同，由数据行的 BC<N>
             * 在匹配期确定数量（f->bcst），此处不重复推导。 */
            int elem = rmd->mem_w > 0 ? rmd->mem_w : 0;
            if (elem <= 0 || rm->bcst * elem != (16 << l)) {
                diag_error_c_at("AS227", a->file, rm->line, rm->col,
                                "invalid broadcast count '{%dto%d}' for "
                                "'%s' (vector width %d, element %d bytes)",
                                rm->bcst ? 1 : 0, rm->bcst, d->mn, 16 << l,
                                elem);
                return false;
            }
        }
        {
            /* {rn-sae}..{rz-sae}：b=1，LL 位编码舍入模式；{sae}：
             * b=1，LL=00。 */
            int  rc = rcv;
            int  ll = rc ? (rc >= 5 ? 0 : rc - 1) : l;
            /* B1（APX）：EVEX.b 固定为 1，但不是广播/舍入。 */
            bool br = rm->bcst != 0 || rc != 0 || f->evexb != 0;
            /* SCC 形式的 GPR 内存宽度由 reg_w 表达（gprm* 的 mem_w=0 是
             * "共享宽度"）；EVEX 路径的 mem_w==0 分支按向量宽度解释，
             * 这里补成实际 GPR 宽度，避免 word/dword/qword 被误判。 */
            int eff_mem_w = rm_mem_w;
            if (f->scc && eff_mem_w == 0) {
                eff_mem_w = rmd->reg_w;
            }
            if (!emit_evex_modrm(a, b, f->map, f->pp, f->w != 0, ll, vvvv,
                                 reg_field, opc, 1, rm,
                                 (rmd->flags & (OPF_VEC | OPF_VEC_ANY)) != 0,
                                 f->ops[rm_idx] == INSN_OP_K, rm_vec_w,
                                 eff_mem_w, f->tuple, z, mask, br, d->mn, line,
                                 col, f->scc ? a->enc_scc : -1, a->enc_dfv)) {
                return false;
            }
        }
        return emit_trailing_imm(a, f, ol, gw, b, d->mn, line, col);
    }

    if (!emit_vex_modrm(a, b, f->map, f->pp, f->w != 0, l, vvvv, reg_field,
                        opc, 1, rm,
                        (rmd->flags & (OPF_VEC | OPF_VEC_ANY)) != 0,
                        f->ops[rm_idx] == INSN_OP_K,
                        f->ops[rm_idx] == INSN_OP_TMM, rm_vec_w,
                        rm_mem_w < 0 ? 0 : rm_mem_w, f->kind == 11,
                        (rmd->flags & OPF_SIB) != 0, d->mn,
                        line, col)) {
        return false;
    }
    if (f->is4) {
        /* XOP /is4：尾随 imm8 的高 4 位是第四个寄存器号，低 4 位保留为 0。
         * 非 EVEX 的 XOP 只有 0–15 号寄存器，第五位寄存器不能静默截断。 */
        int code = ol->ops[is4_idx].reg->code;
        if (code < 0 || code > 15) {
            diag_error_c_at("AS187", a->file, ol->ops[is4_idx].line,
                            ol->ops[is4_idx].col,
                            "invalid VEX register encoding");
            return false;
        }
        put8(b, (unsigned)(code << 4));
        return true;
    }
    return emit_trailing_imm(a, f, ol, gw, b, d->mn, line, col);
}

static void report_match_error(Asm *a, const InsnDef *d,
                               const OperandList *ol, int best_pos,
                               int best_tag, int best_type, int best_vw,
                               int line, int col);

/* 立即数后缀 -> 编码字节宽度；io 随操作数宽度，返回 -1。
 * n1 是隐式 1：操作数仍写在源码里，但没有立即数字节，宽度为 0。 */
static int imm_code_width(int imm) {
    switch (imm) {
    case 1: /* ib */
    case 2: /* ibu */
    case 3: /* ibs */
        return 1;
    case 4: /* iw */
        return 2;
    case 5: /* id */
    case 6: /* is */
    case 7: /* iz */
    case IMM_IDZ: /* idz：与 id 同宽，差别只在扩展方向与 REX.W */
        return 4;
    case IMM_N1: /* n1 */
        return 0;
    default: /* io */
        return -1;
    }
}

/* 立即数形式是否可选。语义见 docs/syntax-v0.1.md：
 * - strict byte/word/dword/qword 只匹配对应宽度的立即数形式；
 * - ibs 短形式仅当立即数为常量且值域满足时匹配，含符号引用一律
 *   跳过（两趟长度稳定；宽形式恒可用）；
 * - n1 要求末尾操作数是**可求值的常量 1**：符号引用与其他常量一律
 *   跳过，落回带立即数字节的宽形式（C1），两趟长度同样稳定。 */
/* 操作数里是否出现 16..31 号向量寄存器。VEX 与 legacy SSE 只有 REX
 * 的三位扩展，寻址不了这些寄存器；这类输入必须交给 EVEX 形式（NASM
 * 同样按寄存器号自动选择 EVEX，`vaddps xmm16,xmm1,xmm2` 编出 62 前缀）。 */
static bool ol_uses_high_vec(const OperandList *ol) {
    for (int i = 0; i < (int)ol->n; i++) {
        const Operand *op = &ol->ops[i];
        if (op->kind == OP_REG && op->reg && op->reg->code > 15 &&
            (op->reg->width == 16 || op->reg->width == 32 ||
             op->reg->width == 64)) {
            return true;
        }
        if (op->kind == OP_MEM && op->index && op->index->code > 15) {
            return true;
        }
    }
    return false;
}

/* 立即数形式在当前操作数下是否可选。三种结果：
 *   IMM_SEL_OK      —— 可选；
 *   IMM_SEL_BLOCKED —— 被 strict/隐式 1/imm8 值域挡掉（不改变报错口径）；
 *   IMM_SEL_RANGE   —— 形状匹配、只有**值域**放不下（ADR-0031 D2），
 *                      全部形式落空时要报值域错误而不是「无匹配形式」。 */
#define IMM_SEL_OK      0
#define IMM_SEL_BLOCKED 1
#define IMM_SEL_RANGE   2

static int insn_imm_selectable(Asm *a, const InsnForm *f,
                               const OperandList *ol, int gw, int64_t *range_v) {
    if (f->ib && !f->imm) {
        /* +ib/+ib2（SSE 的尾随 imm8）：宽度由 f->ibw 给出。APX 的
         * +ibs/+iz（f->imm != 0）走下面的 GPR 立即数判据（ADR-0176 D3）。 */
        int w = f->ibw ? (int)f->ibw : 1;
        for (int i = (int)f->nops - f->ib; i < (int)f->nops; i++) {
            const Operand *p = &ol->ops[i];
            if (p->kind == OP_IMM && p->strict && p->width != w) {
                return IMM_SEL_BLOCKED;
            }
        }
        return IMM_SEL_OK;
    }
    int imm = f->imm;
    if (imm == 0) {
        return IMM_SEL_OK;
    }
    const Operand *iop = &ol->ops[f->nops - 1];
    if (iop->kind != OP_IMM) {
        return IMM_SEL_OK; /* 类型匹配已保证不会发生 */
    }
    int w = imm == 8 ? gw : imm_code_width(imm);
    if (f->kind == 6 && imm == IMM_IZ) {
        /* APX 的 iz 随操作数宽度（ADR-0176 D5）：16 位操作数上是 2 字节，
         * 32/64 位上是 4 字节，所以 `strict word` 只该在 16 位档成立。
         * GPR 的 81/iz 保持原判据（其 16 位 `strict word` 缺口不在本批
         * 范围）。 */
        w = gw == 2 ? 2 : 4;
    }
    if (iop->strict) {
        return w == iop->width ? IMM_SEL_OK : IMM_SEL_BLOCKED;
    }
    /* NASM 方言（ADR-0074 D3）：byte/word/dword/qword 写在立即数上是**宽度
     * 声明**而不是 strict——只收窄候选形式，不禁止更短的优化编码：
     *     add eax, byte 1   → 83 C0 01（只有 imm8 字段接受 byte 声明）
     *     add eax, dword 1  → 83 C0 01（imm8 符号扩展形式仍可选，NASM 同）
     *     mov ecx, word 1   → 无匹配形式（mov r32 没有 imm16 字段，NASM 报
     *                         invalid operand sizes）
     * 声明为 byte 时只认 1 字节字段；更宽的声明接受「精确宽度」或「imm8
     * 符号扩展」两种字段，后者的值域由下面的 ibs/id 逻辑判。 */
    if (iop->decl_w) {
        int dw = w < 0 ? 8 : w; /* io（8 字节立即数）在 imm_code_width 里是 -1 */
        if (iop->decl_w == 1 ? dw != 1 : (dw != 1 && dw != iop->decl_w)) {
            return IMM_SEL_BLOCKED;
        }
    }
    if (imm == IMM_N1) {
        int64_t v;
        if (expr_has_symbol(a, iop->imm) ||
            !eval_maybe_symbol(a, iop->imm, &v, REF_ACC_ADDR)) {
            return IMM_SEL_BLOCKED;
        }
        return v == 1 ? IMM_SEL_OK : IMM_SEL_BLOCKED;
    }
    if (imm == IMM_IBS) {
        /* ASM86 兼容偏好（ADR-0162 D3）：逻辑组（OR/AND/XOR）一律用全宽
         * `81 /x`，从不使用符号扩展的 `83 /x`（`AND DX,0EH`、`AND DI,30H`
         * 在原 5150 ROM 里都是 `81`）；算术/比较组（ADD/ADC/SBB/SUB/CMP）
         * 在数值立即数放得下时用 `83`（`ADD BX,4`、`CMP DI,30H`，内存目的
         * 亦然，如 `CMP WORD PTR [6EH],18H`）。符号立即数已由下面的
         * `expr_has_symbol` 分支排除。组号来自数据行的 `ext`，不按助记符
         * 字符串判断。 */
        if (a->compat_asm86 && f->kind == 4 && f->map == 0 &&
            f->opc == 0x83) {
            unsigned ext = f->ext & 7u;
            if (ext == 1u /* or */ || ext == 4u /* and */ ||
                ext == 6u /* xor */) {
                return IMM_SEL_BLOCKED;
            }
            /* 累加器 AX 目的：原汇编器优先 `05/0D/…/3D iw` 短形
             * （`CMP AX,20H` → `3D 20 00`，不是 `83 F8 20`）。跳过 83
             * 后形式表里的 `ax,imm` 行正好排在 `81` 之前。 */
            if (ol->ops[0].kind == OP_REG && ol->ops[0].reg &&
                ol->ops[0].reg->code == 0 && ol->ops[0].reg->width == 2) {
                return IMM_SEL_BLOCKED;
            }
        }
        int64_t v;
        if (expr_has_symbol(a, iop->imm) ||
            !eval_maybe_symbol(a, iop->imm, &v, REF_ACC_ADDR) ||
            !imm8_ext_fits(v, imm_target_width(a, gw))) {
            return IMM_SEL_BLOCKED;
        }
    }
    /* 零扩展的 32 位立即数（ADR-0032 D1）：只接受 0..0xFFFFFFFF 的常量。
     * 含符号引用一律 BLOCKED（两趟长度一致，`mov r64, sym` 仍落回 C7 的
     * movabs 路径）；值域不符也是 BLOCKED 而不是 RANGE——负数该由符号
     * 扩展形式接住、超界的正数该落到 io，两者都不是错误。 */
    if (imm == IMM_IDZ) {
        int64_t v;
        if (expr_has_symbol(a, iop->imm) ||
            !eval_maybe_symbol(a, iop->imm, &v, REF_ACC_ADDR) || v < 0 ||
            (uint64_t)v > 0xFFFFFFFFu) {
            return IMM_SEL_BLOCKED;
        }
        return IMM_SEL_OK;
    }
    /* 64 位操作数的 32 位立即数字段是**符号扩展**写入的（id/is/iz，
     * ADR-0031 D2）：值必须能从 int32 往返，否则编出来的值与源码不同
     * ——`mov rax, 0xFFFFFFFF` 会变成 `mov rax, -1`。含符号引用时不判
     * （值未知，两趟长度一致），由发射阶段的值域检查兜底。 */
    if (gw == 8 && (imm == 5 || imm == 6 || imm == 7) &&
        !expr_has_symbol(a, iop->imm)) {
        int64_t v;
        if (eval_maybe_symbol(a, iop->imm, &v, REF_ACC_ADDR) &&
            (int64_t)(int32_t)v != v) {
            if (range_v) {
                *range_v = v;
            }
            return IMM_SEL_RANGE;
        }
    }
    return IMM_SEL_OK;
}

/* 段超越前缀：整条指令最多一个，发在指令最前——rep/lock 之后、0x66 与
 * REX 之前，与 NASM 的前缀组序一致（`mov eax, es:[bx]` → 26 66 8B 07）。
 * 语法层已保证它只挂在内存操作数上；16/32 位六个段都可超越，64 位只剩
 * fs/gs（ADR-0031 D5，语法层已拦掉其余四个）。 */
/* 16/32 位寻址里默认段为 SS 的基址/变址（BP/SP 家族）。 */
static bool reg_is_stack_pointer(const RegDef *r) {
    if (!r) {
        return false;
    }
    size_t l = strlen(r->name);
    return l >= 2 && (strcasecmp(r->name + l - 2, "bp") == 0 ||
                      strcasecmp(r->name + l - 2, "sp") == 0);
}

static bool emit_seg_prefix(Asm *a, const OperandList *ol, SBuf *b) {
    const Operand *hit = NULL;

    for (int k = 0; k < (int)ol->n; k++) {
        const Operand *op = &ol->ops[k];
        if (!op->seg) {
            continue;
        }
        if (hit) {
            diag_error_c_at("AS228", a->file, op->line, op->col,
                            "at most one segment override is allowed per "
                            "instruction");
            return false;
        }
        hit = op;
    }
    if (!hit) {
        return true;
    }
    /* ASM86 省略与默认段相同的显式段超越：`ADD AL,DS:[BX]` 与
     * `ADD AL,[BX]` 编成同一串字节（1982 BIOS）。默认段由寻址用的
     * 基址/变址是否为 BP/SP 家族决定：是则 SS，否则 DS。 */
    if (a->asm86 && (hit->seg->code == 2 || hit->seg->code == 3)) {
        int def = (reg_is_stack_pointer(hit->base) ||
                   reg_is_stack_pointer(hit->index))
                      ? 2
                      : 3;
        if ((int)hit->seg->code == def) {
            return true;
        }
    }
    /* 段寄存器编码 0..5 依次为 es/cs/ss/ds/fs/gs，前缀字节
     * 26/2E/36/3E/64/65。不能写成 `0x26 + code * 8`：那个算式在
     * fs(4)/gs(5) 上会绕回 26/2E，静默换成 ES/CS（ADR-0017 D4）。 */
    static const unsigned SEG_BYTE[] = {0x26, 0x2E, 0x36, 0x3E, 0x64, 0x65};
    unsigned              code = (unsigned)hit->seg->code;
    if (code >= sizeof SEG_BYTE / sizeof SEG_BYTE[0]) {
        diag_error_c_at("AS229", a->file, hit->line, hit->col,
                        "segment register '%s' has no prefix encoding",
                        hit->seg->name);
        return false;
    }
    put8(b, SEG_BYTE[code]);
    return true;
}

/* 地址尺寸前缀（0x67）：整条指令最多一个，发在段前缀之后、0x66 与 REX
 * 之前（ADR-0023 D2，顺序 `26 67 66 8B` 与 NASM 一致）。判据只有一句：
 * 内存操作数的地址尺寸不等于模式默认。段前缀同样在语句级发射，故这里
 * 不需要知道是数据表路径还是手写路径。 */
static bool emit_addr_prefix(Asm *a, const OperandList *ol, SBuf *b) {
    const Operand *hit = NULL;

    for (int k = 0; k < (int)ol->n; k++) {
        const Operand *op = &ol->ops[k];
        if (op->kind == OP_MEM && !op->rip_rel) {
            hit = op;
            break;
        }
    }
    if (!hit) {
        return true;
    }
    int abits = mem_addr_bits(a, hit);
    if (!want_addr_prefix(a, abits)) {
        return true;
    }
    /* 32 位地址在 16 位模式下就是 0x67，8086/286 没有这个前缀。
     * 64 位地址在 16 位模式已在解析层拒绝，走不到这里。 */
    if (width_needs_i386(a, abits / 8)) {
        diag_error_c_at("AS230", a->file, hit->line, hit->col,
                        "32-bit addressing requires 80386 or later");
        return false;
    }
    put8(b, 0x67);
    return true;
}

/* 忽略宽度差异时，形式的各个操作数种类是否都对得上。用于「宽度冲突」
 * 诊断的取证：`mov dword [bx], cr0` 的 pos0 也会因 `m16` 报 MATCH_WIDTH，
 * 但真正写错的是 cr0（第 2 个操作数），不该抢成宽度消息。 */
static bool form_matches_kinds_only(const OperandList *ol, const InsnForm *f) {
    int vw = 0, gw = 0;
    for (unsigned p = 0; p < f->nops; p++) {
        int t = match_insn_op(&ol->ops[p], f->ops[p], &vw, &gw);
        if (t == MATCH_KIND || t == MATCH_NEED_SIZE) {
            return false;
        }
    }
    return true;
}

/* 首个 EGPR（r16–r31）操作数；没有则 NULL。只有 REX2 与 EVEX 路径能
 * 编码 bit4 扩展位（ADR-0172 / ADR-0177），传统 GPR 路径必须拒绝而不是
 * 静默截断成 r8。 */
static const Operand *egpr_operand(const OperandList *ol) {
    for (unsigned i = 0; i < (unsigned)ol->n; i++) {
        const Operand *op = &ol->ops[i];
        if (op->kind == OP_REG && op->reg && reg_is_gpr(op->reg) &&
            op->reg->code >= 16) {
            return op;
        }
    }
    return NULL;
}

/* 内存操作数里的首个 EGPR（r16–r31）基址/变址；没有则 NULL。
 * 基址/变址的 bit4 由 REX2 payload 的 B4/X4 承载（ADR-0184 D2），
 * 而 EVEX 的内存基址只有 3 位，不能接住这类地址。 */
static const RegDef *mem_egpr_reg(const OperandList *ol,
                                  const Operand **at) {
    for (unsigned i = 0; i < (unsigned)ol->n; i++) {
        const Operand *op = &ol->ops[i];
        if (op->kind != OP_MEM) {
            continue;
        }
        const RegDef *cand[2] = {op->base, op->index};
        for (int j = 0; j < 2; j++) {
            const RegDef *r = cand[j];
            if (r && reg_is_gpr(r) && r->code >= 16) {
                if (at) {
                    *at = op;
                }
                return r;
            }
        }
    }
    return NULL;
}

static bool enc_insn_db(Asm *a, const InsnDef *d, OperandList *ol, SBuf *b,
                        int line, int col, bool force_vex,
                        int vex_line, int vex_col) {
    /* 诊断一律用用户写的助记符原文（APX SCC 的 `ccmpnz` 不能退回
     * `ccmp`）；只改本地副本的 mn，形式数据仍是同一份。 */
    InsnDef d_alias;
    if (a->enc_mn != NULL) {
        d_alias = *d;
        d_alias.mn = a->enc_mn;
        d = &d_alias;
    }
    int best_pos = -1, best_tag = MATCH_OK, best_type = 0, best_vw = 0;
    bool imm_blocked = false;
    /* 有形式形状全中、只是立即数值域放不下（ADR-0031 D2）。全部落空时
     * 报值域错误——比「无匹配形式」更贴近用户写错的地方。 */
    bool    imm_range = false;
    int64_t imm_range_v = 0;
    bool high_skip = false;   /* 有形式因 16..31 号向量寄存器被跳过 */
    bool mode_skip = false;   /* 有形式因模式门控（B16/B32/B64/n64）被跳过 */
    /* 有形式因 EGPR（r16–r31）没有 REX2 编码位被跳过（ADR-0177 D7）。 */
    bool egpr_skip = false;
    const Operand *egpr = egpr_operand(ol);
    /* 内存基址/变址里的 EGPR：只有 R2OK 传统 GPR 形式有 B4/X4 位
     * （ADR-0184 D1/D3）。EVEX/VEX 形式必须跳过，不能静默截断。 */
    const Operand *mem_egpr_at = NULL;
    const RegDef  *mem_egpr = mem_egpr_reg(ol, &mem_egpr_at);
    /* 首个「内存显式宽度与形式声明冲突」的候选。全部落空时报这条，
     * 而不是 best_pos 那条类型消息——`mov dword [rax], es` 若按 best_pos
     * 会报「操作数 2 必须是 16/32/64 位通用寄存器」（命中的是 `mov gprW,
     * imm` 一类在 pos 1 才失配的形式），与实际写错的地方完全无关
     * （ADR-0054 §8 诊断分级的最小落地）。 */
    const Operand *width_op = NULL;
    int width_got = 0, width_want = 0;
    bool high_vec = ol_uses_high_vec(ol);
    bool bcst_mismatch = false;
    /* 有形式操作数形状全中、只是当前 cpu 缺对应扩展。此时能力缺口比
     * 「操作数类型不对」更贴近真实原因（`cpu avx512f` 下写
     * `vaesenc zmm1, zmm2, zmm3`：形状对得上 EVEX 行，缺的是 vaes）。 */
    bool feat_full = false;
    int  bcst_got = 0;
    const Operand *bcst_op = NULL;
    /* 首个因能力缺口被跳过的形式要求。以助记符级要求为初值：全形式都
     * 落空时（例如操作数个数也不对）仍优先报能力缺口，与原行为一致。 */
    CpuFeat feat_blocked = cpu_has(a, d->feat) ? cpu_feat_zero() : d->feat;

    /* `{vex}` 要求本助记符至少有一条 VEX 形式（生成器里 VEX.* 的
     * `.kind == 0`）。没有就直接报前缀错误，不要让后面的通用匹配
     * 错误盖住真正原因，更不能在只有 EVEX 行时静默发 EVEX。ADR-0143 */
    if (force_vex) {
        bool has_vex = false;
        for (unsigned k = 0; k < d->n_forms; k++) {
            if (INSN_FORMS[d->first_form + k].kind == 0) {
                has_vex = true;
                break;
            }
        }
        if (!has_vex) {
            diag_error_c_at("AS259", a->file, vex_line, vex_col,
                            "'{vex}' requires a VEX-encoded form of '%s'",
                            d->mn);
            return false;
        }
    }

    /* `{evex}` / `{nf}`（ADR-0174）：先判「本助记符有没有可用形式」，让
     * 缺形式与缺操作数两种错误分开报，不让通用匹配错误盖住真正原因
     * （与 `{vex}` 同口径）。`{nf}` 隐含 `{evex}`，故只看 enc_evex。 */
    if (a->enc_evex) {
        bool has_evex = false, has_nf = false;
        for (unsigned k = 0; k < d->n_forms; k++) {
            const InsnForm *f0 = &INSN_FORMS[d->first_form + k];
            if (f0->kind != 6) {
                continue;
            }
            has_evex = true;
            if (f0->nfok) {
                has_nf = true;
            }
        }
        if (!has_evex) {
            diag_error_c_at("AS266", a->file, vex_line, vex_col,
                            "'{evex}' requires an EVEX-encoded form of '%s'",
                            d->mn);
            return false;
        }
        if (a->enc_nf && !has_nf) {
            diag_error_c_at("AS265", a->file, vex_line, vex_col,
                            "'{nf}' requires a form of '%s' that can "
                            "suppress flags",
                            d->mn);
            return false;
        }
    }

    /* `{rex2}`（ADR-0177 D3）：仅 64 位模式，并要求本助记符存在**同
     * 操作数个数**的 R2OK 传统形式。它与 `{vex}`/`{evex}`/`{nf}` 的冲突
     * 已由调用方 encode_insn 统一拦下（ADR-0190 D2），这里不再重复判定。
     * 先判这四项，避免落进 expect_nops 的静默零字节路径（BUG-021 同类）。 */
    if (a->enc_rex2) {
        if (a->bits != 64) {
            diag_error_c_at("AS270", a->file, line, col,
                            "'{rex2}' requires 64-bit mode");
            return false;
        }
        bool has_r2 = false;
        for (unsigned k = 0; k < d->n_forms; k++) {
            const InsnForm *f0 = &INSN_FORMS[d->first_form + k];
            if (f0->r2ok && f0->nops == ol->n) {
                has_r2 = true;
                break;
            }
        }
        if (!has_r2) {
            diag_error_c_at("AS267", a->file, line, col,
                            "'{rex2}' requires a REX2-encoded form of '%s' "
                            "with %u operands",
                            d->mn, ol->n);
            return false;
        }
        /* REX2 是 APX 编码；没有 apx 能力时按既有能力诊断报告。 */
        if (!cpu_has(a, CPU_FEAT_APX)) {
            cpu_allows(a, CPU_FEAT_APX, d->mn, line, col);
            return false;
        }
    }

    /* NASM 的可省略操作数（`insns.dat` 里打成 `xmmreg*` 的那一位）：省略时
     * 取第一个操作数的值——
     *     vpor     ymm0, ymm1   ≡ vpor ymm0, ymm0, ymm1
     *     vpsrldq  xmm6, 8      ≡ vpsrldq xmm6, xmm6, 8
     *     vpaddw   ymm2, [mem]  ≡ vpaddw ymm2, ymm2, [mem]
     * tatum 的数据表用 `role` 记 vvvv 归属（0=保留、1=NDS、2=NDD、3=NDS3），
     * 带 vvvv 的形式第二位正是 NASM 打 `*` 的那一位，所以这条规则不需要
     * 给数据表加标记。ADR-0074 D3 */
    if (a->nasm && ol->n >= 2 && ol->n < 4 && ol->ops[0].kind == OP_REG) {
        for (unsigned k = 0; k < d->n_forms; k++) {
            const InsnForm *f = &INSN_FORMS[d->first_form + k];
            if (f->nops != ol->n + 1 || f->nops < 3 || f->role == 0 ||
                f->noopt) {
                continue;
            }
            for (int p = ol->n; p > 1; p--) {
                ol->ops[p] = ol->ops[p - 1];
            }
            ol->ops[1] = ol->ops[0];
            /* 装饰符只属于目的操作数，复制过来的那份必须清掉，否则
             * `vpor ymm0{k1}, ymm1` 会按「两个操作数都带 mask」去匹配。 */
            ol->ops[1].mask = 0;
            ol->ops[1].zeroing = false;
            ol->ops[1].bcst = 0;
            ol->ops[1].rc = 0;
            ol->n++;
            break;
        }
    }

    /* `--compat asm86`：`op reg,reg` 时原汇编器把目的寄存器编进
     * ModRM.reg（8B/2B/32 等「读」方向），而 tatum 形式表先列存储方向。
     * 两个操作数都是寄存器且存在「首操作数只收寄存器」的形式时，只考虑
     * 这类形式（ADR-0162 D3）。 */
    bool asm86_reg_first = false;
    if (a->compat_asm86 && ol->n == 2 && ol->ops[0].kind == OP_REG &&
        ol->ops[1].kind == OP_REG) {
        for (unsigned k = 0; k < d->n_forms; k++) {
            const InsnForm *f = &INSN_FORMS[d->first_form + k];
            if (f->nops == 2 &&
                (INSN_OP_DESCS[f->ops[0]].flags & 2) &&
                form_matches_kinds_only(ol, f)) {
                asm86_reg_first = true;
                break;
            }
        }
    }
    /* 形式表里没有「首操作数只收寄存器」的变体时（如 `TEST gprmW,gprW`
     * 只有 `85 /r` 一个方向），ASM86 仍把**第一个**寄存器编进 ModRM.reg：
     * 两个操作数交换后交给 `rm,reg` 形式即可得到同一字节（`TEST AX,CX`
     * → `85 C1` 而非 `85 C8`）。TEST/XCHG 一类两个寄存器对称，交换不影响
     * 语义。 */
    if (a->compat_asm86 && !asm86_reg_first && ol->n == 2 &&
        ol->ops[0].kind == OP_REG && ol->ops[1].kind == OP_REG) {
        for (unsigned k = 0; k < d->n_forms; k++) {
            const InsnForm *f = &INSN_FORMS[d->first_form + k];
            if (f->nops == 2 &&
                !(INSN_OP_DESCS[f->ops[0]].flags & 2) &&
                (INSN_OP_DESCS[f->ops[1]].flags & 2) &&
                form_matches_kinds_only(ol, f)) {
                Operand t = ol->ops[0];
                ol->ops[0] = ol->ops[1];
                ol->ops[1] = t;
                break;
            }
        }
    }

    for (unsigned k = 0; k < d->n_forms; k++) {
        const InsnForm *f = &INSN_FORMS[d->first_form + k];
        if (asm86_reg_first && !(INSN_OP_DESCS[f->ops[0]].flags & 2)) {
            continue;
        }
        /* `{vex}` 只选生成器里 `VEX.*` 对应的 kind 0；EVEX/legacy
         * 行即使操作数匹配也不能参与首匹配（ADR-0143）。 */
        if (force_vex && f->kind != 0) {
            continue;
        }
        /* `{evex}`/`{nf}` 只选 EVEX 形式；`{nf}` 还要求该形式声明 NFOK。
         * SEL 标记的形式（APX 与同名传统形式同签名）反过来只在显式选择
         * 下可达——隐式匹配必须让给传统行，否则 `add rax, rbx` 会改用
         * EVEX 编码、字节与 NASM 不同（ADR-0174 D5）。 */
        if (a->enc_evex && f->kind != 6) {
            continue;
        }
        if (a->enc_nf && !f->nfok) {
            continue;
        }
        if (f->sel && !a->enc_evex) {
            continue;
        }
        /* ADR-0177 D4：`{rex2}` 只命中 R2OK 传统形式；出现 EGPR 时，
         * 非 EVEX 且非 R2OK 的形式没有 bit4 编码位，必须跳过（否则
         * emit_modrm 只会发 code & 7，静默编成 r8）。 */
        if (a->enc_rex2 && !f->r2ok) {
            continue;
        }
        if (egpr && !a->enc_evex && f->kind != 6 && f->kind != 12 &&
            !f->r2ok) {
            egpr_skip = true;
            continue;
        }
        /* 内存 EGPR 比寄存器 EGPR 更严：EVEX 的内存基址只有 3 位，
         * kind 6/12 也接不住，只有传统 GPR 形式的 B4/X4 可用。 */
        if (mem_egpr && !(f->kind == 4 && f->r2ok)) {
            egpr_skip = true;
            continue;
        }
        /* APX SCC（ADR-0196）：只有 ccmp/ctest 的助记符后缀能命中
         * `SCC` 形式；反过来，SCC 助记符只允许命中 SCC 形式。 */
        if (f->scc) {
            if (a->enc_scc < 0) {
                continue;
            }
        } else if (a->enc_scc >= 0) {
            continue;
        }
        if (f->nops != ol->n) {
            continue;
        }
        /* 模式限定的形式：push imm 的立即数长度跟着模式默认操作数尺寸
         * 走（bits 16 → iw、bits 32 → id、bits 64 → is），三个形式不能
         * 共用一行（ADR-0024 D3）。n64 是它的镜像
         * （ADR-0020 D3）：GPR 形式的 r32 必须在**匹配阶段**就排除，
         * 否则它会先接走 `jmp [rax]` 一类本应落到 rm64 的写法。
         * FIXED（kind 2）的 n64 仍留在发射阶段判——它没有操作数、
         * 接不走别的形式，而且「push es 在 64 位不可用」这句文案
         * 比「操作数必须是 16 位寄存器」准确得多（TC-014 冻结）。
         * MOFFS（kind 8）的 n64 也在匹配阶段排除：长模式的 A0–A3 是
         * 8 字节绝对地址，与 16/32 位的「偏移」不是一回事，且 NASM 在
         * 长模式也不走它，排除后回落 ModRM，字节不变（ADR-0024 §8.1）。 */
        if ((f->b16 && a->bits != 16) || (f->b32 && a->bits != 32) ||
            (f->b64 && a->bits != 64) ||
            (f->n64 && a->bits == 64 &&
             (f->kind == 4 || f->kind == 8)) ||
            /* 传统 SSE 的 `.W.` 就是 REX.W（kind 1 是唯一把 f->w 当
             * REX.W 用的种类；VEX/EVEX 的 W 位在 32 位模式下合法）。
             * 16/32 位模式没有 REX，build_rex 会静默丢掉这一位，
             * `fxsave64 [eax]` 于是编出与 `fxsave [eax]` 相同的字节
             * 且不报错（TC-047 实测）。必须在匹配阶段排除，
             * 才能落到下面「instruction ... not available in N-bit
             * mode」这句准确文案上。 */
            (f->kind == 1 && f->w && a->bits != 64) ||
            /* EVEX（kind 6）只存在于长模式：32/16 位模式下 0x62 是
             * BOUND 的操作码，绝不是前缀。此前没有这道门，`bits 32` 下
             * `vaesenc zmm1, zmm2, zmm3` 会静默编出 `62 …` 这种在实机上
             * 必然 #UD 的字节（TC-048 实测，连既有 AVX-512 行同病）。
             * VEX（kind 2/7）在 32 位模式合法，不受影响。 */
            (f->kind == 6 && a->bits != 64) ||
            /* REX2（kind 12）只在长模式成立：bits 16/32 下的 D5 不是前缀。 */
            (f->kind == 12 && a->bits != 64)) {
            mode_skip = true;
            continue;
        }
        /* {k}/{z} 装饰符只允许 EVEX 形式 */
        if (f->kind != 6) {
            bool decorated = false;
            for (int p = 0; p < (int)ol->n; p++) {
                if (ol->ops[p].mask || ol->ops[p].zeroing ||
                    ol->ops[p].bcst || ol->ops[p].rc) {
                    decorated = true;
                    break;
                }
            }
            if (decorated) {
                continue;
            }
        }
        if ((f->kind == 0 || f->kind == 1) && high_vec) {
            high_skip = true;
            continue;
        }
        int vw = 0, gw = 0, pos = 0, tag = MATCH_OK;
        for (; pos < f->nops; pos++) {
            tag = match_insn_op(&ol->ops[pos], f->ops[pos], &vw, &gw);
            if (tag != MATCH_OK) {
                break;
            }
        }
        if (tag == MATCH_OK) {
            /* 64 位通用寄存器在非 64 位模式下没有编码路径（`bits 32`/`16`
             * 没有 REX）。legacy/GPR 与 SSE 的发射路径已有自己的宽度/模式
             * 判定（AS185、AS105 等；`umonitor rax` 的 AS234 更具体），
             * 只有 VEX/EVEX/XOP 这条共用路径缺一道统一的模式门。只看
             * OP_REG：`m64` 内存操作数（`fld qword [eax]` 等）在 32 位
             * 模式合法，不能按 f->w 一刀切。 */
            if ((f->kind == 0 || f->kind == 6 || f->kind == 11) &&
                a->bits != 64) {
                for (int p = 0; p < (int)ol->n; p++) {
                    const Operand *op = &ol->ops[p];
                    if (op->kind == OP_REG && op->reg &&
                        reg_is_gpr(op->reg) && op->reg->width == 8) {
                        diag_error_c_at("AS185", a->file, op->line, op->col,
                                        "64-bit operand is not available in "
                                        "%d-bit mode",
                                        a->bits);
                        return false;
                    }
                }
            }
            int sel = insn_imm_selectable(a, f, ol, gw, &imm_range_v);
            if (sel != IMM_SEL_OK) {
                if (sel == IMM_SEL_RANGE) {
                    imm_range = true;
                } else {
                    imm_blocked = true;
                }
                continue;
            }
            /* 广播数量参与匹配：同一操作数签名下，半宽转换与 vfpclass 的
             * L0/L1/L2 广播行只差 {1toN} 的数量，靠行序无法区分，必须按
             * 数据行登记的 BC<N> 过滤。 */
            if (f->bcst) {
                bool bc_ok = false;
                for (int p = 0; p < (int)ol->n; p++) {
                    if (ol->ops[p].bcst == (int)f->bcst) {
                        bc_ok = true;
                        break;
                    }
                }
                if (!bc_ok) {
                    if (!bcst_mismatch) {
                        bcst_mismatch = true;
                        for (int p = 0; p < (int)ol->n; p++) {
                            if (ol->ops[p].bcst) {
                                bcst_got = ol->ops[p].bcst;
                                bcst_op = &ol->ops[p];
                            }
                        }
                    }
                    continue;
                }
            }
            /* 0F 及以上的操作码映射（0F / 0F38 / 0F3A）是 80286 才引入的
             * 空间，8086 上没有这些字节。按**映射级**规则挡，而不是逐行
             * 补 feature——42 条 0F 行漏标一条就漏放一条，将来新增的行
             * 也要重新记得标。分支形式例外：jcc 的近形式（0F 8x）与短
             * 形式（7x）共用一行（BR.jcc:8x:7x），在这里挡掉会把短形式
             * 也一起弄丢；8086/286 的长分支由 emit_branch_form 展开处理。 */
            if (f->map != 0 && f->br == 0 && !cpu_has(a, CPU_FEAT_I286)) {
                /* 覆盖已记录的行级要求：8086 上「整个 0F 空间不存在」
                 * 才是用户要先知道的事，比「movzx 要 386」更根本。 */
                feat_blocked = CPU_FEAT_I286;
                feat_full = true;
                continue;
            }
            /* 逐形式能力检查：同一助记符可混有 VEX/EVEX 等不同扩展
             * 要求的形式（InsnDef.feat 只登记首形式的最低要求）。
             * 这里**不能**立即报错返回：非 EVEX 形式对向量宽度只做
             * 「是不是向量寄存器」的形状匹配，xmm/ymm/zmm 都能命中，
             * 真正的宽度校验在后面的 emit 阶段。若在此返回，同一助记符
             * 的 EVEX 形式就永远轮不到——FMA 的 VEX 行要求 fma、EVEX
             * 行只要 avx512f，而 avx512f 的能力闭包（父级 avx2）不含
             * fma，`cpu avx512f` 会因此编不出任何 EVEX FMA。故记下首个
             * 能力缺口继续试后面的形式，全部落空时再报。 */
            if (!cpu_has(a, f->feat)) {
                if (cpu_feat_is_zero(feat_blocked)) {
                    feat_blocked = f->feat;
                }
                feat_full = true;
                continue;
            }
            /* AVX512VL：128/256 位的 EVEX 形式在硬件上属于 VL 扩展，
             * 即使数据行只登记了 avx512f 也必须再要求 avx512vl。
             * 例外是 LL 被忽略的标量形式（.LIG.，如 vaddss xmm1{rz-sae}），
             * 它们只属 AVX512F。无装饰符且存在 VEX 等价形式的输入在上一
             * 轮循环里已命中 VEX 形式，不会走到这里。 */
            if (f->kind == 6 && !f->lig && form_ll(f, ol, vw) < 2 &&
                !cpu_allows(a, CPU_FEAT_AVX512VL, d->mn, line, col)) {
                return false;
            }
            /* 段前缀与地址前缀都在语句级发射（ADR-0023 D2）：手写编码
             * 路径同样需要它们，放在这里不必每条路径各写一遍。 */
            return emit_insn_form(a, d, f, ol, vw, gw, b, line, col);
        }
        /* 同一失配位置上的两个候选里，「内存缺显式宽度」比「只收寄存器的
         * 类型不符」更贴近用户要补的东西（ADR-0120 D1）：`cvtsi2sd xmm0,
         * [eax]` 的首个形式是只收寄存器的 `r32`（报 KIND），同一助记符的
         * `m32!/m64!` 形式在问尺寸（报 NEED_SIZE）；严格大于会让行序在前的
         * 那条抢走诊断，把「补个 dword」说成「必须是通用寄存器」，而 VEX
         * 形态（没有同位的只收寄存器候选）一直报得对。行序属于语义
         * （INV-04），所以平局规则改在这里而不是重排数据行。 */
        bool better = pos > best_pos;
        if (!better && pos == best_pos && tag == MATCH_NEED_SIZE &&
            best_tag == MATCH_KIND && pos < (int)ol->n &&
            ol->ops[pos].kind == OP_MEM) {
            better = true;
        }
        if (better) {
            best_pos = pos;
            best_tag = tag;
            best_type = f->ops[pos];
            best_vw = vw;
        }
        /* 宽度冲突单独记一份：它比「最靠后的失配位置」更贴近用户写错
         * 的地方。只认内存的**显式**宽度（`op->width > 0`）与正数
         * `mem_w` 的对比；随 L / 不限 / 远指针源（负值）交给既有路径。 */
        if (tag == MATCH_WIDTH && !width_op && pos < (int)ol->n &&
            ol->ops[pos].kind == OP_MEM && ol->ops[pos].width > 0) {
            const InsnOpDesc *rd = &INSN_OP_DESCS[f->ops[pos]];
            if (rd->mem_w > 0 && rd->mem_w != ol->ops[pos].width &&
                form_matches_kinds_only(ol, f)) {
                width_op = &ol->ops[pos];
                width_got = ol->ops[pos].width;
                width_want = rd->mem_w;
            }
        }
    }

    /* 有形式只差广播数量时，报广播数量错误比报操作数类型错误更贴近
     * 实际写错的地方（类型是匹配的，错的是 {1toN} 的 N）。 */
    if (bcst_mismatch) {
        diag_error_c_at("AS231", a->file, bcst_op->line, bcst_op->col,
                        "invalid broadcast count '{%dto%d}' for '%s'", 1,
                        bcst_got, d->mn);
        return false;
    }

    /* 有形式形状全中、只缺扩展：优先报能力缺口，否则用户会看到
     * 「操作数必须是 xmm/ymm」这类误导性提示。 */
    if (feat_full) {
        cpu_allows(a, feat_blocked, d->mn, line, col);
        return false;
    }

    /* 全部形式失败。个数都不符时按首个形式的期望个数报告。 */
    if (best_pos < 0) {
        if (high_skip) {
            for (int p = 0; p < (int)ol->n; p++) {
                const Operand *op = &ol->ops[p];
                if (op->kind == OP_REG && op->reg && op->reg->code > 15) {
                    diag_error_c_at("AS186", a->file, op->line, op->col,
                                    "register '%s' is not encodable by '%s': "
                                    "xmm/ymm 16-31 require an EVEX form",
                                    op->reg->name, d->mn);
                    return false;
                }
            }
        }
        if (egpr_skip && (egpr || mem_egpr)) {
            if (mem_egpr) {
                /* 形式级拒收沿用 AS264：该形式没有能承载 EGPR 地址的
                 * B4/X4 位（ADR-0184 D1）。 */
                diag_error_c_at("AS264", a->file, mem_egpr_at->line,
                                mem_egpr_at->col,
                                "extended general-purpose register '%s' is not "
                                "usable as a memory base or index",
                                mem_egpr->name);
                return false;
            }
            diag_error_c_at("AS269", a->file, egpr->line, egpr->col,
                            "register '%s' is not encodable by '%s': "
                            "GPR 16-31 require an APX REX2 form",
                            egpr->reg->name, d->mn);
            return false;
        }
        if (!cpu_feat_is_zero(feat_blocked)) {
            cpu_allows(a, feat_blocked, d->mn, line, col);
            return false;
        }
        if (imm_blocked) {
            const Operand *iop = &ol->ops[ol->n - 1];
            diag_error_c_at("AS232", a->file, iop->line, iop->col,
                            "no immediate form of '%s' matches the strict %d-bit"
                            " operand", d->mn, iop->width * 8);
            return false;
        }
        /* 装饰符把同个数（且唯一同个数）的非 EVEX 形式全部过滤掉时，
         * expect_nops 会静默返回 true（got==want），导致语句不报错、
         * 零字节输出。此路径必须报装饰符错误。 */
        bool same_nops = false;
        for (unsigned k = 0; k < d->n_forms; k++) {
            if (INSN_FORMS[d->first_form + k].nops == ol->n) {
                same_nops = true;
                break;
            }
        }
        if (same_nops) {
            for (int p = 0; p < (int)ol->n; p++) {
                if (ol->ops[p].mask || ol->ops[p].zeroing ||
                    ol->ops[p].bcst || ol->ops[p].rc) {
                    diag_error_c_at("AS233",
                                    a->file, ol->ops[p].line, ol->ops[p].col,
                                    "decorator is only valid on EVEX forms; "
                                    "instruction '%s' has no matching EVEX "
                                    "form",
                                    d->mn);
                    return false;
                }
            }
        }
        /* 操作数个数对得上、却一个形式都没走到：只可能是模式门控
         * （B16/B32/B64）把该助记符的全部形式排除了（`bits 32` 的
         * `les`/`lds`、`bits 64` 的 `pusha` 一族）。少了这条，
         * expect_nops 会因 got == want 静默返回 true——语句零字节输出
         * 且不报错（BUG-021）。 */
        if (same_nops && mode_skip) {
            diag_error_c_at("AS234", a->file, line, col,
                            "instruction '%s' is not available in %d-bit mode",
                            d->mn, a->bits);
            return false;
        }
        return expect_nops(a, d->mn, ol->n,
                           INSN_FORMS[d->first_form].nops, line, col);
    }
    /* 内存显式宽度与形式声明冲突。与 imm_range 同理放在 `best_pos < 0`
     * 之外：其他形式的末位失配会留下针对**它自己**的提示，把真正的
     * 原因盖掉（`mov dword [rax], es` → 「操作数 2 必须是通用寄存器」）。 */
    if (width_op) {
        diag_error_c_at("AS235", a->file, width_op->line, width_op->col,
                        "operand %d of '%s' must be a %d-byte memory operand "
                        "(explicit size is %d bytes)",
                        (int)(width_op - ol->ops) + 1, d->mn, width_want,
                        width_got);
        return false;
    }
    /* 形状全中、只有值放不进 32 位字段（ADR-0031 D2）。这条必须放在
     * `best_pos < 0` 之外：否则其他形式（`mov gprmW,gprW` 之类）会先留下
     * 「操作数 2 必须是通用寄存器」这种**针对另一个形式**的提示，把真正
     * 的原因（值域）盖掉。 */
    if (imm_range) {
        const Operand *iop = &ol->ops[ol->n - 1];
        diag_error_c_at("AS200", a->file, iop->line, iop->col,
                        "value %" PRId64
                        " out of range for '%s': a 64-bit operand takes a "
                        "sign-extended 32-bit immediate",
                        imm_range_v, d->mn);
        return false;
    }
    /* 有形式只是因为「非 64 位模式才可编码」被排除（N64），且**操作数
     * 本身是匹配的**：真实原因是模式，不是操作数写错。此时报「64 位模式
     * 不可用」比报「必须是 16 位寄存器」更贴近用户意图。
     * 判据必须是「忽略 n64 重跑一遍匹配也成立」——只看「有没有 r32
     * 操作数」会把 `mov es, eax` 这类**形状**不对的写法也报成模式问题
     * （`mov` 的 cr 行同样是 n64 + 2 操作数）。 */
    if (a->bits == 64) {
        for (unsigned k = 0; k < d->n_forms; k++) {
            const InsnForm *nf = &INSN_FORMS[d->first_form + k];
            if (!nf->n64 || nf->nops != ol->n) {
                continue;
            }
            int  vw2 = 0, gw2 = 0;
            bool same = true;
            for (unsigned p = 0; p < (unsigned)ol->n; p++) {
                if (match_insn_op(&ol->ops[p], nf->ops[p], &vw2, &gw2) !=
                    MATCH_OK) {
                    same = false;
                    break;
                }
            }
            if (same && insn_imm_selectable(a, nf, ol, gw2, NULL) ==
                            IMM_SEL_OK) {
                diag_error_c_at("AS202", a->file, line, col,
                                "instruction '%s' is not available in 64-bit "
                                "mode",
                                d->mn);
                return false;
            }
        }
    }
    report_match_error(a, d, ol, best_pos, best_tag, best_type, best_vw, line,
                       col);
    return false;
}

/* 操作数类别不符的文案。MATCH_KIND 与 MATCH_WIDTH 各查一列诊断类别
 * （`err_kind` / `err_width`），文案只有这一份：宽度冲突额外需要「期望的
 * 向量宽度」（`want_vw`）与「别提内存」（`reg_only`——操作数已经确定是
 * 寄存器，`或是一个内存操作数` 那半句是噪音）。 */
static void report_operand_class(Asm *a, const InsnDef *d, int type,
                                 const Operand *op, int pos, int cls,
                                 int want_vw, bool reg_only) {
    const InsnOpDesc *bd = &INSN_OP_DESCS[type];
    switch (cls) {
    case OPE_IMM8:
        diag_error_c_at("AS096", a->file, op->line, op->col,
                        "instruction requires an 8-bit immediate operand");
        return;
    case OPE_ST:
        diag_error_c_at("AS097", a->file, op->line, op->col,
                        "operand %d of '%s' must be an x87 stack register",
                        pos + 1, d->mn);
        return;
    case OPE_ST0:
        diag_error_c_at("AS098", a->file, op->line, op->col,
                        "operand %d of '%s' must be st(0)", pos + 1, d->mn);
        return;
    case OPE_AX:
        diag_error_c_at("AS099", a->file, op->line, op->col,
                        "operand %d of '%s' must be 'ax'", pos + 1, d->mn);
        return;
    case OPE_CL:
        diag_error_c_at("AS100", a->file, op->line, op->col,
                        "operand %d of '%s' must be 'cl'", pos + 1, d->mn);
        return;
    case OPE_AL:
        diag_error_c_at("AS101", a->file, op->line, op->col,
                        "operand %d of '%s' must be 'al'", pos + 1, d->mn);
        return;
    case OPE_IMM:
        diag_error_c_at("AS102", a->file, op->line, op->col,
                        "operand %d of '%s' must be an immediate operand",
                        pos + 1, d->mn);
        return;
    case OPE_MEM:
        diag_error_c_at("AS103", a->file, op->line, op->col,
                        "operand %d of '%s' must be a memory operand",
                        pos + 1, d->mn);
        return;
    case OPE_VEC_REGMEM:
        diag_error_c_at("AS104", a->file, op->line, op->col,
                        "operand %d of '%s' must be an xmm or ymm register or "
                        "a memory operand",
                        pos + 1, d->mn);
        return;
    case OPE_GPR:
        /* reg_w 的单位是字节，文案要的是位——漏了 * 8 会印出「2-bit」。 */
        diag_error_c_at("AS105", a->file, op->line, op->col,
                        "operand %d of '%s' must be a %d-bit general register",
                        pos + 1, d->mn, bd->reg_w * 8);
        return;
    case OPE_GPR_RANGE:
        diag_error_c_at("AS106", a->file, op->line, op->col,
                        "operand %d of '%s' must be a 16/32/64-bit general "
                        "register",
                        pos + 1, d->mn);
        return;
    case OPE_GPR_REGMEM:
    case OPE_GPR_REGMEM_RANGE:
    case OPE_GPR_REGMEM_EXPL: {
        /* 宽度冲突时操作数**已经**是通用寄存器，再补「或是一个内存操作数」
         * 只是噪音：这三档在宽度路径上只保留寄存器侧的宽度要求（`setz ax`
         * 的文案因此与 TC-069 一致）。类别不符时才提内存。 */
        const char *alt = reg_only
                              ? ""
                              : cls == OPE_GPR_REGMEM_EXPL
                                    ? " or a memory operand with an explicit "
                                      "size"
                                    : " or a memory operand";
        if (cls == OPE_GPR_REGMEM_RANGE) {
            diag_error_c_at("AS106", a->file, op->line, op->col,
                            "operand %d of '%s' must be a 16/32/64-bit general "
                            "register%s",
                            pos + 1, d->mn, alt);
        } else {
            diag_error_c_at("AS105", a->file, op->line, op->col,
                            "operand %d of '%s' must be a %d-bit general "
                            "register%s",
                            pos + 1, d->mn, bd->reg_w * 8, alt);
        }
        return;
    }
    case OPE_VEC_MEM:
        diag_error_c_at("AS107", a->file, op->line, op->col,
                        "operand %d of '%s' must be an xmm register or a "
                        "memory operand",
                        pos + 1, d->mn);
        return;
    case OPE_VEC: { /* 期望宽度：描述符固定宽度优先，其次共享向量宽度 */
        int want = bd->reg_w ? bd->reg_w : want_vw;
        diag_error_c_at("AS108", a->file, op->line, op->col,
                        "operand %d of '%s' must be a %s register",
                        pos + 1, d->mn,
                        want == 64 ? "zmm" : (want == 32 ? "ymm" : "xmm"));
        return;
    }
    case OPE_VEC3:
        diag_error_c_at("AS109", a->file, op->line, op->col,
                        "operand %d of '%s' must be an xmm, ymm or zmm "
                        "register",
                        pos + 1, d->mn);
        return;
    case OPE_KREG:
        diag_error_c_at("AS110", a->file, op->line, op->col,
                        "operand %d of '%s' must be a mask register",
                        pos + 1, d->mn);
        return;
    case OPE_SREG:
        diag_error_c_at("AS111", a->file, op->line, op->col,
                        "operand %d of '%s' must be a segment register "
                        "(es, cs, ss or ds)",
                        pos + 1, d->mn);
        return;
    case OPE_CREG:
        diag_error_c_at("AS112", a->file, op->line, op->col,
                        "operand %d of '%s' must be a control register "
                        "(cr0, cr2-cr4 or cr8)",
                        pos + 1, d->mn);
        return;
    case OPE_DREG:
        diag_error_c_at("AS113", a->file, op->line, op->col,
                        "operand %d of '%s' must be a debug register "
                        "(dr0-dr7)",
                        pos + 1, d->mn);
        return;
    case OPE_TREG:
        diag_error_c_at("AS114", a->file, op->line, op->col,
                        "operand %d of '%s' must be a test register "
                        "(tr3-tr7)",
                        pos + 1, d->mn);
        return;
    case OPE_MMX:
        diag_error_c_at("AS115", a->file, op->line, op->col,
                        "operand %d of '%s' must be an mm register or a %d-byte "
                        "memory operand",
                        pos + 1, d->mn, bd->mem_w > 0 ? bd->mem_w : 8);
        return;
    case OPE_VSIB:
        diag_error_c_at("AS116", a->file, op->line, op->col,
                        "operand %d of '%s' must be a memory operand with a "
                        "%s vector index (e.g. [rax+%s2])",
                        pos + 1, d->mn,
                        bd->idx_w == 64 ? "zmm"
                        : (bd->idx_w == 32 ? "ymm" : "xmm"),
                        bd->idx_w == 64 ? "zmm"
                        : (bd->idx_w == 32 ? "ymm" : "xmm"));
        return;
    case OPE_FARPTR:
        diag_error_c_at("AS117", a->file, op->line, op->col,
                        "operand %d of '%s' must be a '<segment>:<offset>' "
                        "far pointer",
                        pos + 1, d->mn);
        return;
    default:
        diag_error_c_at("AS118", a->file, op->line, op->col,
                        "operand %d of '%s' must be an xmm or ymm register",
                        pos + 1, d->mn);
        return;
    }
}

/* 报告匹配失败原因。文案由 INSN_OP_DESCS 的诊断类别驱动：新增类型词
 * 复用既有类别即可，不需要在这里增加分支。 */
static void report_match_error(Asm *a, const InsnDef *d, const OperandList *ol,
                               int best_pos, int best_tag, int best_type,
                               int best_vw, int line, int col) {
    const Operand    *op = &ol->ops[best_pos];
    const InsnOpDesc *bd = &INSN_OP_DESCS[best_type];

    if (best_tag == MATCH_NEED_SIZE) {
        const char *sizes = bd->size_hint == OPH_WORD    ? "word"
                            : bd->size_hint == OPH_TWORD ? "tword"
                            : bd->size_hint == OPH_BYTE  ? "byte"
                            : bd->size_hint == OPH_DWORD ? "dword"
                                                         : "dword or qword";
        diag_error_c_at("AS119", a->file, op->line, op->col,
                        "operand size required for '%s' (add %s)", d->mn,
                        sizes);
        return;
    }
    if (best_tag == MATCH_WIDTH) {
        if (op->kind == OP_MEM) {
            diag_error_c_at("AS120", a->file, line, col,
                            "operand size mismatch in '%s'",
                            d->mn);
            return;
        }
        /* 寄存器侧的宽度冲突：与类别不符同源，只换一列诊断类别，并把
         * 期望宽度交给 OPE_VEC（`reg_only` 去掉「或是一个内存操作数」）。 */
        report_operand_class(a, d, best_type, op, best_pos, bd->err_width,
                             best_vw, true);
        return;
    }
    report_operand_class(a, d, best_type, op, best_pos, bd->err_kind, 0, false);
}

static bool dispatch_insn(Asm *a, const char *mn, int mline, int mcol,
                          OperandList *ol, SBuf *b, bool force_vex,
                          int vex_line, int vex_col) {
    int line = mline, col = mcol;

    /* fs/gs 是 82386 起才有的（regs.dat 的 cpu 列）。在统一入口拦，
     * 一处覆盖数据库形式、FIXED 形式与手写路径——行级 feature 做不到：
     * `mov r16/m16, sreg` 是一行覆盖全部段寄存器（ADR-0017 D2）。 */
    for (int k = 0; k < (int)ol->n; k++) {
        const Operand *op = &ol->ops[k];
        if (op->kind == OP_REG &&
            !reg_cpu_allows(a, op->reg, op->line, op->col)) {
            return false;
        }
    }

    /* APX 扩展寄存器（r16–r31）作内存基址/变址的 bit4 由 REX2 payload 的
     * B4/X4 承载（ADR-0184 D2），因此不再在入口拒绝；cpu 未启用 APX 时
     * 按能力缺口报 AS085。形式级的放行由匹配阶段的 `r2ok` 过滤决定。 */
    for (int k = 0; k < (int)ol->n; k++) {
        const Operand *op = &ol->ops[k];
        if (op->kind != OP_MEM) {
            continue;
        }
        const RegDef *cand[2] = {op->base, op->index};
        for (int j = 0; j < 2; j++) {
            const RegDef *r = cand[j];
            if (r && reg_is_gpr(r) && r->code > 15 &&
                !reg_cpu_allows(a, r, op->line, op->col)) {
                return false;
            }
        }
    }

    /* 字符串指令属于基线能力，不受 cpu 限制；只接受无操作数形式。
     * movsd/cmpsd 带操作数时继续按同名 SSE 指令处理。 */
    const StrInsnDef *str = string_lookup(mn);
    if (str && (ol->n == 0 || (strcasecmp(mn, "movsd") != 0 &&
                               strcasecmp(mn, "cmpsd") != 0))) {
        return enc_string(a, ol, str, b, line, col);
    }

    /* APX 条件比较/测试（ADR-0196）：`ccmp<cc>`/`ctest<cc>` 按 SCC
     * 后缀换成基础助记符，SCC 值由语句级字段交给 EVEX 发射。 */
    int cc_scc = ccmp_alias_scc(mn);
    if (cc_scc >= 0) {
        a->enc_scc = cc_scc;
        a->enc_mn = mn;
        const InsnDef *base = insn_db_lookup(ccmp_base_mnemonic(mn));
        if (base) {
            return enc_insn_db(a, base, ol, b, line, col, force_vex, vex_line,
                               vex_col);
        }
        /* 不可达：insns.dat 必含基础助记符 ccmp/ctest。 */
    }

    /* TC-227 / ADR-0167：NASM 别名。宽度固定别名在匹配前把源操作数的
     * 宽度补上（等价于写 byte/word），并校验寄存器源；纯改名别名直接
     * 换成基础助记符。诊断一律用别名原文。 */
    const RenameAlias *ra = rename_alias_lookup(mn);
    if (ra) {
        if (ra->src_w != 0) {
            if (ol->n != 2) {
                return expect_nops(a, mn, ol->n, 2, line, col);
            }
            Operand *src = &ol->ops[1];
            if (src->kind == OP_MEM) {
                if (src->width == 0) {
                    src->width = ra->src_w;
                } else if (src->width != ra->src_w) {
                    diag_error_c_at("AS120", a->file, line, col,
                                    "operand size mismatch in '%s'", mn);
                    return false;
                }
            } else if (src->kind == OP_REG) {
                if (!reg_is_gpr(src->reg) || src->reg->width != ra->src_w) {
                    diag_error_c_at(
                        "AS105", a->file, src->line, src->col,
                        "operand 2 of '%s' must be a %d-bit general register",
                        mn, ra->src_w * 8);
                    return false;
                }
            }
        }
        const InsnDef *base = insn_db_lookup(ra->base);
        if (base) {
            return enc_insn_db(a, base, ol, b, line, col, force_vex, vex_line,
                               vex_col);
        }
        /* 不可达：别名表只登记数据表中存在的基础助记符。 */
    }

    /* 别名：把隐含 imm8 注入操作数表后走基础指令的通用编码。
     * 两组来源——谓词比较（`cmp<token><type>`，ADR-0118）与
     * PCLMULQDQ（固定 imm8，ADR-0121）。
     * 注入的操作数留在 ol 里，随语句正常释放；诊断用别名原文。 */
    InsnAlias ca;
    if (cmp_alias_parse(mn, &ca) || pclmul_alias_parse(mn, &ca)) {
        /* VEX 族接受三操作数；省略中位（两操作数）是 NASM 方言特性，
         * 与基础 `vcmpps` 的接受口径保持一致。k-only 别名（`eq_oq`）
         * 只接受 `k, src, src` 三操作数（ADR-0191 D3）。 */
        bool nops_ok = ca.k_only
                           ? (ol->n == 3)
                           : (ca.vex ? (ol->n == 3 || (a->nasm && ol->n == 2))
                                     : (ol->n == 2));
        if (!nops_ok) {
            return expect_nops(a, mn, ol->n, ca.vex ? 3 : 2, line, col);
        }
        /* k-only：目的必须是掩码寄存器（判据同 OPK_KREG）。VEX 目的
         * （xmm/ymm）NASM 拒绝，这里沿用 AS121 保持改动前行为。 */
        if (ca.k_only) {
            const Operand *dst = &ol->ops[0];
            if (dst->kind != OP_REG || !dst->reg || dst->reg->width != 0 ||
                dst->reg->mmx || dst->reg->tmm || dst->reg->code > 7) {
                diag_error_c_at("AS121", a->file, line, col,
                                "unsupported instruction '%s'", mn);
                return false;
            }
        }
        const InsnDef *base = insn_db_lookup(ca.base);
        if (!base) {
            diag_error_c_at("AS121", a->file, line, col,
                            "unsupported instruction '%s'", mn);
            return false;
        }
        LangExpr *e = (LangExpr *)xmalloc(sizeof *e);
        memset(e, 0, sizeof *e);
        e->kind = LANG_EXPR_NUMBER;
        e->line = line;
        e->col = col;
        e->u.text = ca.imm; /* 借用静态串，lang_expr_free 不释放 */
        Operand *op = &ol->ops[ol->n++];
        memset(op, 0, sizeof *op);
        op->kind = OP_IMM;
        op->imm = e;
        op->line = line;
        op->col = col;
        return enc_insn_db(a, base, ol, b, line, col, force_vex,
                           vex_line, vex_col);
    }

    /* 已迁移至模式数据库（tools/insns.dat）的指令由通用引擎编码；
     * CPU 能力要求随模式数据一同登记。 */
    const InsnDef *idf = insn_db_lookup(mn);
    if (idf) {
        /* 能力检查下放到逐形式（enc_insn_db）里做。InsnDef.feat 只是
         * 首形式的要求，在这里拦截会把同一助记符的其它形式（尤其要求
         * 更低/不同的 EVEX 形式）一并封死：FMA 的 VEX 行要 fma、EVEX
         * 行只要 avx512f，而 avx512f 的闭包不含 fma。 */
        return enc_insn_db(a, idf, ol, b, line, col, force_vex,
                           vex_line, vex_col);
    }

    /* 其余手写指令均为基线能力，不做 cpu 限制。 */
    if (strcasecmp(mn, "in") == 0 || strcasecmp(mn, "out") == 0) {
        return enc_in_out(a, ol, mn, b, line, col);
    }
    if (strcasecmp(mn, "sgdt") == 0) {
        return enc_desc_mem(a, ol, mn, 0, cpu_feat_zero(), 10, b, line, col);
    }
    if (strcasecmp(mn, "sidt") == 0) {
        return enc_desc_mem(a, ol, mn, 1, cpu_feat_zero(), 10, b, line, col);
    }
    if (strcasecmp(mn, "lgdt") == 0) {
        return enc_desc_mem(a, ol, mn, 2, cpu_feat_zero(), 10, b, line, col);
    }
    if (strcasecmp(mn, "lidt") == 0) {
        return enc_desc_mem(a, ol, mn, 3, cpu_feat_zero(), 10, b, line, col);
    }
    if (strcasecmp(mn, "invlpg") == 0) {
        return enc_desc_mem(a, ol, mn, 7, CPU_FEAT_I386, 1, b, line, col);
    }
    if (strcasecmp(mn, "sldt") == 0) {
        return enc_desc_rm(a, ol, mn, false, 0, true, b, line, col);
    }
    if (strcasecmp(mn, "str") == 0) {
        return enc_desc_rm(a, ol, mn, false, 1, true, b, line, col);
    }
    if (strcasecmp(mn, "lldt") == 0) {
        return enc_desc_rm(a, ol, mn, false, 2, false, b, line, col);
    }
    if (strcasecmp(mn, "ltr") == 0) {
        return enc_desc_rm(a, ol, mn, false, 3, false, b, line, col);
    }
    if (strcasecmp(mn, "verr") == 0) {
        return enc_desc_rm(a, ol, mn, false, 4, false, b, line, col);
    }
    if (strcasecmp(mn, "verw") == 0) {
        return enc_desc_rm(a, ol, mn, false, 5, false, b, line, col);
    }
    if (strcasecmp(mn, "smsw") == 0) {
        return enc_desc_rm(a, ol, mn, true, 4, true, b, line, col);
    }
    if (strcasecmp(mn, "lmsw") == 0) {
        return enc_desc_rm(a, ol, mn, true, 6, false, b, line, col);
    }
    diag_error_c_at("AS121", a->file, mline, mcol,
                    "unsupported instruction '%s'",
                    mn);
    return false;
}

/* 独立装饰符组：NASM 把舍入/SAE 写成单独的操作数
 * （`vaddss xmm1, xmm2, xmm3, {rn-sae}`），不挂在任何寄存器后面。
 * 这里把它从操作数里摘出来，通过 *rc 带出，由调用方挂到目的操作数上
 * ——后续校验与编码路径因此与"挂在目的操作数后面"完全一致。掩码、
 * 广播、零合并仍必须紧贴操作数，不能单独成组。
 *
 * 位置不限最后一段：带立即数的指令 NASM 把 {sae} 写在 imm8 **之前**
 * （`vcmpps k1, zmm2, zmm3, {sae}, 0`），若只认最后一段就会把这种唯一
 * 的 NASM 写法判成"操作数过多"。因此按顺序找第一个以 '{' 开头的段，
 * 摘掉它、后续操作数前移。 */
static bool extract_tail_decorator(Asm *a, const LangTok *v, Slice *sl,
                                  size_t *pcount, int *rc, int *dline,
                                  int *dcol) {
    size_t  count = *pcount;
    size_t  at = count; /* == count 表示没有独立装饰符组 */
    Operand dec;

    for (size_t k = 0; k < count;) {
        size_t s = sl[k].start;
        if (!is_punct(&v[s], "{")) {
            k++;
            continue;
        }
        /* 助记符之后的选择装饰符（`add {nf} rax, rbx`）：与语句头写法
         * 等价（ADR-0174 实测两侧同字节），摘掉后接着扫。`{vex}` 不走
         * 这里——它由 asm_body 的语句头通道处理，留在此处仍报 AS122。 */
        if (k == 0) {
            unsigned sel = head_prefix_at(v, s + 3, s);
            if (sel & 4u) {
                a->enc_nf = 1;
                a->enc_evex = 1;
            } else if (sel & 2u) {
                a->enc_evex = 1;
            } else if (sel & 8u) {
                a->enc_rex2 = 1;
            } else {
                sel = 0;
            }
            if (sel && sl[k].len > 3) {
                /* 装饰符与后面的操作数同属一个切片（没有逗号分隔），
                 * 把切片前移到装饰符之后，再从头扫一遍。 */
                sl[k].start += 3;
                sl[k].len -= 3;
                continue;
            }
            if (sel) {
                /* 整片就是一个装饰符：整片摘掉。 */
                if (count > 1) {
                    memmove(&sl[0], &sl[1], (count - 1) * sizeof *sl);
                }
                count--;
                *pcount = count;
                continue;
            }
        }
        if (k == 0) {
            diag_error_c_at("AS122", a->file, v[s].line, v[s].col,
                            "decorator must follow an operand");
            return false;
        }
        at = k;
        break;
    }
    if (at == count) {
        return true;
    }
    size_t start = sl[at].start;
    size_t end = start + sl[at].len;
    memset(&dec, 0, sizeof dec);
    size_t i = start;
    if (!parse_decorators(a, v, &i, end, &dec)) {
        return false;
    }
    if (i != end) {
        diag_error_c_at("AS123", a->file, v[i].line, v[i].col,
                        "unexpected token in decorator");
        return false;
    }
    if (!dec.rc) {
        diag_error_c_at("AS124", a->file, v[start].line, v[start].col,
                        "only a rounding or SAE decorator may stand alone; "
                        "masks and broadcasts must follow an operand");
        return false;
    }
    for (size_t k = at + 1; k < count; k++) {
        if (is_punct(&v[sl[k].start], "{")) {
            diag_error_c_at("AS073", a->file, v[start].line, v[start].col,
                            "duplicate rounding decorator");
            return false;
        }
    }
    *rc = dec.rc;
    *dline = v[start].line;
    *dcol = v[start].col;
    if (at + 1 < count) {
        memmove(&sl[at], &sl[at + 1], (count - at - 1) * sizeof *sl);
    }
    *pcount = count - 1;
    return true;
}

/* `{dfv=...}` 的 4 个标志位（ADR-0196）：位序 OF,SF,ZF,CF。 */
static int dfv_flag_bit(const char *name) {
    if (strcasecmp(name, "cf") == 0) {
        return 1;
    }
    if (strcasecmp(name, "zf") == 0) {
        return 2;
    }
    if (strcasecmp(name, "sf") == 0) {
        return 4;
    }
    if (strcasecmp(name, "of") == 0) {
        return 8;
    }
    return 0;
}

/* 摘取操作数区开头的 `{dfv=...}`，把 DFV 存进 Asm。花括号可紧接
 * 第一个操作数而不写逗号（NASM 实测允许），所以返回 start 而不是直接
 * 改数组。非 dfv 的花括号原样交给后续操作数/装饰器解析。 */
static bool take_dfv_prefix(Asm *a, const LangTok *v, size_t n,
                            size_t *start) {
    *start = 0;
    if (n < 3 || !is_punct(&v[0], "{") || v[1].kind != LANG_TOK_IDENT ||
        strcasecmp(v[1].text, "dfv") != 0) {
        return true;
    }
    if (!is_punct(&v[2], "=")) {
        diag_error_c_at("AS271", a->file, v[2].line, v[2].col,
                        "expected '=' in '{dfv=...}'");
        return false;
    }
    size_t j = 3;
    unsigned bits = 0;
    if (j < n && is_punct(&v[j], "}")) {
        j++;
    } else {
        for (;;) {
            if (j >= n || v[j].kind != LANG_TOK_IDENT) {
                diag_error_c_at("AS271", a->file,
                                j < n ? v[j].line : v[0].line,
                                j < n ? v[j].col : v[0].col,
                                "expected a condition flag in '{dfv=...}'");
                return false;
            }
            int bit = dfv_flag_bit(v[j].text);
            if (bit == 0) {
                diag_error_c_at("AS271", a->file, v[j].line, v[j].col,
                                "invalid '{dfv=...}' flag '%s'", v[j].text);
                return false;
            }
            bits |= (unsigned)bit;
            j++;
            if (j < n && is_punct(&v[j], ",")) {
                j++;
                continue;
            }
            if (j < n && is_punct(&v[j], "}")) {
                j++;
                break;
            }
            diag_error_c_at("AS271", a->file,
                            j < n ? v[j].line : v[0].line,
                            j < n ? v[j].col : v[0].col,
                            "expected ',' or '}' in '{dfv=...}'");
            return false;
        }
    }
    a->enc_dfv = (unsigned char)bits;
    a->enc_dfv_set = 1;
    if (j < n && is_punct(&v[j], ",")) {
        j++;
    }
    *start = j;
    return true;
}

static bool parse_operands(Asm *a, const LangIrStmt *s, size_t body,
                           OperandList *out) {
    out->n = 0;
    if (body >= s->n) {
        return true;
    }
    const LangTok *merged = NULL;
    size_t         m = 0;
    bool           merged_owned = false;
    if (!merge_local_refs(a, s->v + body, s->n - body, &merged, &m,
                          &merged_owned)) {
        return false;
    }
    size_t begin = 0;
    bool   ok = take_dfv_prefix(a, merged, m, &begin);
    Slice *slices = NULL;
    size_t count = 0;
    if (ok) {
        ok = split_operands(a, merged, m, begin, s->line, s->col, &slices,
                            &count);
    }
    if (ok) {
        /* `{dfv=...}` 只允许在第一个操作数位置；take_dfv_prefix 只摘
         * 开头那个，剩下的花括号若仍是 dfv 就是放错了位置。 */
        for (size_t k = 0; k < count; k++) {
            size_t b = slices[k].start;
            size_t e = b + slices[k].len;
            if (e - b >= 3 && is_punct(&merged[b], "{") &&
                merged[b + 1].kind == LANG_TOK_IDENT &&
                strcasecmp(merged[b + 1].text, "dfv") == 0 &&
                is_punct(&merged[b + 2], "=")) {
                diag_error_c_at("AS272", a->file, merged[b].line,
                                merged[b].col,
                                "'{dfv=...}' must be the first operand of "
                                "ccmp/ctest");
                ok = false;
                break;
            }
        }
    }
    int tail_rc = 0, tail_line = s->line, tail_col = s->col;
    if (ok && count > 0) {
        ok = extract_tail_decorator(a, merged, slices, &count, &tail_rc,
                                    &tail_line, &tail_col);
    }
    if (ok && count > 4) {
        diag_error_c_at("AS125", a->file, s->line, s->col, "too many operands");
        ok = false;
    }
    if (ok) {
        for (size_t k = 0; k < count; k++) {
            if (!parse_operand(a, merged + slices[k].start, slices[k].len,
                               &out->ops[out->n])) {
                ok = false;
                break;
            }
            out->n++;
        }
    }
    if (ok && tail_rc) {
        if (out->ops[0].rc) {
            diag_error_c_at("AS073", a->file, tail_line, tail_col,
                            "duplicate rounding decorator");
            ok = false;
        } else {
            out->ops[0].rc = tail_rc;
        }
    }
    if (!ok) {
        for (int k = 0; k < out->n; k++) {
            operand_free(&out->ops[k]);
        }
        out->n = 0;
    }
    free(slices);
    if (merged_owned) {
        free((void *)merged); /* 文本借用池，只释放数组 */
    }
    return ok;
}

/* ASM86：裸标识符作直接分支目标（而不是内存操作数）的助记符。 */
static bool asm86_branch_mnemonic(const char *mn) {
    static const char *const BR[] = {
        "jmp",  "call", "jz",   "jnz",  "je",   "jne",  "jc",   "jnc",
        "ja",   "jae",  "jb",   "jbe",  "jg",   "jge",  "jl",   "jle",
        "jo",   "jno",  "js",   "jns",  "jp",   "jnp",  "jpe",  "jpo",
        "loop", "loope", "loopz", "loopne", "loopnz", "jcxz", "jecxz",
        "jrcxz", NULL
    };
    for (size_t i = 0; BR[i]; i++) {
        if (strcasecmp(mn, BR[i]) == 0) {
            return true;
        }
    }
    return false;
}

static bool encode_insn(Asm *a, const LangIrStmt *s, size_t body, SBuf *b,
                        bool force_vex, int vex_line, int vex_col) {
    const LangTok *head = &s->v[body];
    PrefixKind     pfx = PFX_NONE;

    if (prefix_kind(head->text, &pfx)) {
        /* 段前缀词（`fs movsb`）：fs/gs 是 386 起才有的。 */
        if (is_seg_prefix(pfx) &&
            !reg_cpu_allows(a, reg_lookup(head->text), head->line,
                            head->col)) {
            return false;
        }
        if (body + 1 >= s->n || s->v[body + 1].kind != LANG_TOK_IDENT) {
            diag_error_c_at("AS236", a->file, head->line, head->col,
                            "'%s' must be followed by an instruction",
                            head->text);
            return false;
        }
        head = &s->v[body + 1];
        body++;
        PrefixKind nested;
        if (prefix_kind(head->text, &nested)) {
            diag_error_c_at("AS237", a->file, head->line, head->col,
                            "'%s' cannot follow instruction prefix '%s'",
                            head->text, prefix_name(pfx));
            return false;
        }
    }

    if (a->asm86) {
        a->asm86_branch = asm86_branch_mnemonic(head->text);
        a->asm86_no_width =
            strcasecmp(head->text, "lds") == 0 ||
            strcasecmp(head->text, "les") == 0;

        /* `XLAT CS:K11`：段超越 + 裸符号只取段前缀，不编 ModRM
         * （insns.dat 的 xlat 是无操作数形式，ADR-0162 D2）。 */
        if ((strcasecmp(head->text, "xlat") == 0 ||
             strcasecmp(head->text, "xlatb") == 0) &&
            s->n - body == 4 && s->v[body + 1].kind == LANG_TOK_IDENT &&
            is_punct(&s->v[body + 2], ":") &&
            s->v[body + 3].kind == LANG_TOK_IDENT) {
            const RegDef *sr = reg_lookup(s->v[body + 1].text);
            if (sr && sr->sreg && sr->code >= 0 && sr->code <= 3) {
                put8(b, (unsigned)(0x26 + sr->code * 8));
                put8(b, 0xD7);
                return true;
            }
        }

        /* MASM 的隐式串操作：`LODS sym` / `STOS sym` 等按符号宽度选
         * b/w/d 形式，不产生 ModRM（ADR-0162 D2）。 */
        {
            static const struct {
                const char *mn;
                unsigned    op8, op16;
            } STR[] = {
                {"lods", 0xAC, 0xAD}, {"stos", 0xAA, 0xAB},
                {"movs", 0xA4, 0xA5}, {"scas", 0xAE, 0xAF},
                {"cmps", 0xA6, 0xA7},
            };
            for (size_t si = 0; si < sizeof STR / sizeof STR[0]; si++) {
                if (strcasecmp(head->text, STR[si].mn) != 0) {
                    continue;
                }
                if (s->n - body != 2 ||
                    s->v[body + 1].kind != LANG_TOK_IDENT) {
                    break;
                }
                int w = asm86_width_find(a, s->v[body + 1].text);
                if (w != 1 && w != 2 && w != 4) {
                    w = 1;
                }
                if (w == 4) {
                    put8(b, 0x66);
                }
                put8(b, w == 1 ? STR[si].op8 : STR[si].op16);
                return true;
            }
        }


        if ((strcasecmp(head->text, "jmp") == 0 ||
             strcasecmp(head->text, "call") == 0) &&
            s->n - body == 2 && s->v[body + 1].kind == LANG_TOK_IDENT) {
            const char *tname = s->v[body + 1].text;
            int64_t     dummy = 0;
            const LangSymbol *sym =
                asm_equ_find(a, tname, &dummy)
                    ? NULL
                    : lang_symtab_find(&a->syms, tname);
            bool far_label = sym != NULL && asm86_far_find(a, tname);
            if (sym && sym->section >= 0 &&
                (sym->section != a->cur || far_label) &&
                a->secs[sym->section].absolute && a->cur >= 0 &&
                a->secs[a->cur].absolute) {
                put8(b, strcasecmp(head->text, "jmp") == 0 ? 0xEA : 0x9A);
                put_le(b, sym->offset, 2);
                put_le(b, a->secs[sym->section].abs_base >> 4, 2);
                return true;
            }
        }

        /* FAR 过程里的裸 `RET`/`RET n`：MASM 编成 RETF（CB/CA）。 */
        if (strcasecmp(head->text, "ret") == 0 && a->proc_depth > 0 &&
            a->proc[a->proc_depth - 1].far) {
            if (body + 1 >= s->n) {
                put8(b, 0xCB);
                return true;
            }
            LangExpr *e = NULL;
            if (!asm_parse_expr(a, s->v + body + 1, s->n - body - 1, &e)) {
                return false;
            }
            int64_t v = 0;
            bool    eok = asm_eval(a, e, &v, REF_ACC_ADDR);
            lang_expr_free(e);
            if (!eok) {
                return false;
            }
            put8(b, 0xCA);
            put_le(b, (uint64_t)v, 2);
            return true;
        }
    }

    OperandList ol;
    ol.n = 0;
    bool ok = parse_operands(a, s, body + 1, &ol);
    /* `{rex2}` 与 `{vex}`/`{evex}`/`{nf}` 三类编码选择装饰符互斥
     * （ADR-0190 D1）。判定放在操作数解析之后：`{rex2}` 既可写在语句
     * 头，也可紧邻助记符之后（后者由 parse_operands 的
     * extract_tail_decorator 记录），此时两个标志才都可靠；同时它也在
     * 数据库/手写/字符串指令全部分派之前，一处覆盖所有路径。冲突必须
     * 先于「本助记符有没有 VEX/REX2 形式」报告，否则 `{rex2} {vex} add`
     * 会落进 AS259、`{vex} vaddps {rex2}` 会落进 AS267。`{nf}` 已置
     * enc_evex，故只看 enc_evex。 */
    if (ok && a->enc_rex2 && (force_vex || a->enc_evex)) {
        int cline = vex_line ? vex_line : head->line;
        int ccol = vex_line ? vex_col : head->col;
        diag_error_c_at("AS268", a->file, cline, ccol,
                        "'{rex2}' cannot be combined with '{vex}', '{evex}' "
                        "or '{nf}'");
        ok = false;
    }
    /* APX SCC（ADR-0196）：助记符后缀给出 SCC，DFV 既可写
     * `{dfv=...}`（parse_operands 已摘），也可写成第一个 0..15 常量。
     * 常量在这里求值并从操作数表摘掉，使形式匹配仍按 2 个机器操作数
     * 进行；符号表达式必须在当前 pass 可解析（等价 NASM 的 spec4）。 */
    int scc = ok ? ccmp_alias_scc(head->text) : -1;
    if (ok && scc >= 0) {
        a->enc_scc = scc;
        a->enc_mn = head->text;
    }
    if (ok && scc >= 0 && !a->enc_dfv_set && ol.n > 0 &&
        ol.ops[0].kind == OP_IMM) {
        int64_t dfv = 0;
        if (!asm_eval(a, ol.ops[0].imm, &dfv, REF_ACC_ADDR)) {
            ok = false;
        } else if (dfv < 0 || dfv > 15) {
            diag_error_c_at("AS274", a->file, ol.ops[0].line, ol.ops[0].col,
                            "default flags value must be 0..15");
            ok = false;
        } else {
            a->enc_dfv = (unsigned char)dfv;
            a->enc_dfv_set = 1;
            operand_free(&ol.ops[0]);
            for (int k = 1; k < ol.n; k++) {
                ol.ops[k - 1] = ol.ops[k];
            }
            ol.n--;
            memset(&ol.ops[ol.n], 0, sizeof ol.ops[0]);
        }
    }
    if (ok && a->enc_dfv_set && scc < 0) {
        diag_error_c_at("AS272", a->file, head->line, head->col,
                        "'{dfv=...}' is only valid with ccmp/ctest");
        ok = false;
    }
    if (ok && scc >= 0 && !a->enc_dfv_set) {
        diag_error_c_at("AS273", a->file, head->line, head->col,
                        "ccmp/ctest require a default flags operand "
                        "('{dfv=...}' or 0..15 constant)");
        ok = false;
    }
    /* ASM86：`TEST reg,mem` 与 `TEST mem,reg` 是同一编码，tatum 的
     * 形式表只收后者；交换一次再匹配（ADR-0162 D2）。 */
    if (ok && a->asm86 && ol.n == 2 && strcasecmp(head->text, "test") == 0 &&
        ol.ops[0].kind == OP_REG && ol.ops[1].kind == OP_MEM) {
        Operand t = ol.ops[0];
        ol.ops[0] = ol.ops[1];
        ol.ops[1] = t;
    }
    /* 段超越是单条指令级的前缀：`mov es:[bx], ds:[si]` 这类两个段前缀
     * 的写法必须在这里拦掉（发射阶段才拦会给出一条匹配失败的错）。 */
    if (ok) {
        int nseg = 0;
        for (int k = 0; k < ol.n; k++) {
            if (ol.ops[k].seg) {
                nseg++;
            }
        }
        if (nseg > 1) {
            diag_error_c_at("AS228", a->file, ol.ops[0].line, ol.ops[0].col,
                            "at most one segment override is allowed per "
                            "instruction");
            ok = false;
        }
    }
    if (ok && pfx != PFX_NONE) {
        ok = validate_prefix(a, pfx, head, &ol, head->line, head->col);
    }

    SBuf tmp;
    sbuf_init(&tmp);
    Section *cur_sec = &a->secs[a->cur];
    size_t   reloc_base = cur_sec->n_relocs;
    size_t   body_base = b->len;
    if (ok) {
        ok = dispatch_insn(a, head->text, head->line, head->col, &ol, &tmp,
                           force_vex, vex_line, vex_col);
    }
    /* 指令体首字节是 0x9B（FWAIT）时要先发它：x87 的 WAIT 变体
     * （fstsw/fstcw/fstenv/fsave）编出来的是「FWAIT 指令 + 带前缀的指令」，
     * 而 `9B` 是独立指令、不是可被前缀修饰的操作码，所以它必须排在
     * 段超越与 0x67 之前——NASM 发 `9B 67 DD 38`，反过来的
     * `67 9B DD 38` 虽然等价解码但字节不同（BUG-032 / ADR-0122 D3）。
     * 无前缀时两种写法字节相同，因此剥离后统一按此顺序发出。 */
    size_t body_off = 0;
    if (ok && tmp.len > 0 && (unsigned char)tmp.data[0] == 0x9B) {
        put8(b, 0x9B);
        body_off = 1;
    }
    /* 前缀组：语句级 rep/lock → 段超越 → 0x67（ADR-0023 D2）。
     * 指令体在 tmp 里自己发 0x66/REX，所以这三行必须写在拼装之前。 */
    if (ok && pfx != PFX_NONE) {
        put8(b, prefix_byte(pfx));
    }
    if (ok) {
        ok = emit_seg_prefix(a, &ol, b);
    }
    if (ok) {
        ok = emit_addr_prefix(a, &ol, b);
    }
    /* 被剥掉的首字节也是「指令体位移」的一部分，但 `tmp` 内的重定位与
     * RIP 回填偏移都相对 tmp 起点，所以换算时要把它减掉。 */
    int body_shift = (int)(b->len - body_base) - (int)body_off;
    if (ok && body_shift > 0) {
        /* 指令体内记录的重定位偏移与 RIP 回填项都相对 tmp 起点。 */
        for (size_t k = reloc_base; k < cur_sec->n_relocs; k++) {
            cur_sec->relocs[k].offset += (uint64_t)body_shift;
        }
    }
    if (ok && tmp.len > body_off) {
        sbuf_putn(b, tmp.data + body_off, tmp.len - body_off);
    }
    if (ok) {
        ok = resolve_rip_fixes(a, b, body_shift);
    }
    sbuf_free(&tmp);
    for (int i = 0; i < ol.n; i++) {
        operand_free(&ol.ops[i]);
    }
    return ok;
}

/* ================================================================
 * 数据伪指令
 * ================================================================ */

static int data_width(const char *head) {
    if (strcasecmp(head, "db") == 0) {
        return 1;
    }
    if (strcasecmp(head, "dw") == 0) {
        return 2;
    }
    if (strcasecmp(head, "dd") == 0) {
        return 4;
    }
    return 8; /* dq */
}

static bool is_data_directive(const char *head) {
    return strcasecmp(head, "db") == 0 || strcasecmp(head, "dw") == 0 ||
           strcasecmp(head, "dd") == 0 || strcasecmp(head, "dq") == 0;
}

/* 宽数据伪指令（ADR-0168 D1）：本仓只接受空写法（0 字节）；带操作数需要
 * 80/128/256/512 位初值格式，超出本批范围，继续按既有路径报 AS121。 */
static bool is_wide_data_directive(const char *head) {
    return strcasecmp(head, "dt") == 0 || strcasecmp(head, "do") == 0 ||
           strcasecmp(head, "dy") == 0 || strcasecmp(head, "dz") == 0;
}

/* 值域检查并小端写出 width 字节（仅第二趟调用）。
 *
 * `wrap` 为真时**跳过值域检查**，只写低 width 字节——那是 `trunc(...)`
 * 的语义（ADR-0061 D2）。截断在这里是显式的：调用方已经声明「我只要
 * 低位」，再报 AS023 就是自相矛盾。写入字节数与检查路径完全一致，
 * 两趟定长不受影响。
 *
 * `--number-overflow warn`（ADR-0068）下越界改报 AS241 警告后**继续
 * 写低 width 字节**：与 `wrap` 的差别只在于「有没有一条警告」，字节
 * 完全相同。`wrap` 优先——`trunc` 是逐点的显式声明，不再提示。 */
static bool emit_value(Asm *a, int64_t v, int width, const char *dir,
                       int line, int col, bool wrap) {
    int bits = width * 8;
    /* ASM86/MASM 的立即数按操作数宽度截断（`AND mem8, NOT 80H` 取低 8
     * 位）：本方言用的是 8086 汇编器的既定语义（ADR-0162 D2）。 */
    if (a->asm86 && !wrap && bits > 0 && bits < 64) {
        uint64_t mask = (1ULL << bits) - 1;
        uint64_t uv = (uint64_t)v & mask;
        v = (uv >> (bits - 1)) ? (int64_t)(uv | ~mask) : (int64_t)uv;
    }
    if (!wrap && bits < 64) {
        int64_t  lo = -(int64_t)(1ULL << (bits - 1));
        uint64_t hi = (1ULL << bits) - 1;
        if (v < lo || (v >= 0 && (uint64_t)v > hi)) {
            if (a->number_overflow) {
                diag_warn_c_at("AS241", a->file, line, col,
                               "value %" PRId64 " out of range for %s, "
                               "truncated to %d bits",
                               v, dir, bits);
            } else {
                diag_error_c_at("AS023", a->file, line, col,
                                "value %" PRId64 " out of range for %s", v,
                                dir);
                return false;
            }
        }
    }
    uint64_t u = (uint64_t)v;
    SBuf    *bytes = &a->secs[a->cur].bytes;
    for (int k = 0; k < width; k++) {
        sbuf_putc(bytes, (char)((u >> (8 * k)) & 0xFF));
    }
    return true;
}

/* 定义在 float/double 一节，这里先用。 */
static bool eval_float_bits(Asm *a, const LangExpr *e, int width,
                            uint64_t *out);

/* 表达式是否「只是一个浮点字面量」（可带一元 + / -）。
 * NASM 的 `dd 1.5` 是浮点常量而非整数表达式：它按目标宽度的浮点格式
 * 写位模式（`dd 1.5` → `00 00 C0 3F`），因此必须在走整数求值之前拦下。
 * 只认裸字面量与一元符号，`dd 1.5 + 1` 一类仍按整数表达式报 AS011。 */
static bool is_float_literal(const LangExpr *e) {
    if (e->kind == LANG_EXPR_UNARY &&
        (strcmp(e->u.unary.op, "+") == 0 || strcmp(e->u.unary.op, "-") == 0)) {
        e = e->u.unary.operand;
    }
    return e->kind == LANG_EXPR_FLOAT;
}

/* 写出数据伪指令表达式操作数（db/dw/dd/dq）。
 * 对象模式（elf64/win64）：符号引用按宽度产生绝对重定位，字段写常量
 * 部分，加数 = 字段值，跳过值域检查；纯常量（含同节差消解）保持原值域
 * 检查。bin：原路径（全量解析，行为不变）。 */
static bool emit_data_value(Asm *a, const LangExpr *e, int width,
                            const char *dir, int line, int col, bool wrap) {
    /* NASM 方言：`dd <float>` / `dq <float>` 按浮点格式写位模式。
     * db/dw 在 NASM 里对应 8/16 位浮点格式，本实现暂不支持（见
     * ADR-0074 §4 偏离表），仍走下面的整数路径报 AS011。 */
    if (a->nasm && (width == 1 || width == 2 || width == 4 || width == 8) &&
        !wrap && is_float_literal(e)) {
        uint64_t bits = 0;
        if (!eval_float_bits(a, e, width, &bits)) {
            return false;
        }
        SBuf *bytes = &a->secs[a->cur].bytes;
        for (int k = 0; k < width; k++) {
            sbuf_putc(bytes, (char)((bits >> (8 * k)) & 0xFF));
        }
        return true;
    }
    if (lang_fmt_is_obj(a->format) && a->pass == 2 && expr_has_symbol(a, e)) {
        int64_t     field = 0;
        bool        has_reloc = false;
        const char *name = NULL;
        const char *wrt = NULL;
        int         sec_idx = -1;
        if (!eval_write(a, e, &field, &has_reloc, &name, &sec_idx,
                        REF_ACC_ADDR, false, &wrt)) {
            return false;
        }
        Section *s = &a->secs[a->cur];
        if (has_reloc && wrt) {
            /* 数据字段上的 `wrt`（ADR-0090 D3、ADR-0092 D2–D6）。NASM 在
             * 这里不检查字段宽度，会写出「1/2 字节字段 + 宽重定位」的坏
             * 对象；本实现按 wrt_field 的宽度规则拒收（登记为偏离）。 */
            uint32_t type   = 0;
            int64_t  addend = 0;
            if (!wrt_field(a, wrt, false, width, false, field,
                           (uint32_t)s->bytes.len, &type, &field, &addend,
                           e->line, e->col)) {
                return false;
            }
            if (!reloc_add(a, a->cur, (uint32_t)s->bytes.len, type, name,
                           sec_idx, addend, e->line, e->col)) {
                return false;
            }
        } else if (has_reloc) {
            /* 截断是**编译期**断言（「我知道这值有多宽」），而重定位项
             * 的最终值由链接器填、宽度不确定——两者语义冲突，直接拒绝
             * （ADR-0061 D3）。bin 模式的符号有确定值，不走这条分支。 */
            if (wrap) {
                diag_error_c_at("AS239", a->file, e->line, e->col,
                                "'trunc' requires a numeric operand "
                                "(a relocatable symbol has no fixed value)");
                return false;
            }
            /* 格式对宽度的支持由 reloc_add 统一裁决（win64 无 8/16 位、
             * macho64 连 32 位绝对都没有）。 */
            if (!reloc_add(a, a->cur, (uint32_t)s->bytes.len,
                           reloc_type_for_width(width), name, sec_idx, field,
                           e->line, e->col)) {
                return false;
            }
        } else if (!emit_value(a, field, width, dir, line, col, wrap)) {
            return false;
        } else {
            return true;
        }
        /* 写字段字节（带重定位的字段不做值域检查） */
        uint64_t u = (uint64_t)field;
        for (int k = 0; k < width; k++) {
            sbuf_putc(&s->bytes, (char)((u >> (8 * k)) & 0xFF));
        }
        return true;
    }
    int64_t val;
    return asm_eval(a, e, &val, REF_ACC_ADDR) &&
           emit_value(a, val, width, dir, line, col, wrap);
}

/* 向缓冲区追加 n 个相同字节（预留空间与对齐填充共用）。 */
static void sbuf_fill(SBuf *b, unsigned char v, uint64_t n) {
    char chunk[256];
    memset(chunk, v, sizeof chunk);
    while (n > 0) {
        size_t k = n > sizeof chunk ? sizeof chunk : (size_t)n;
        sbuf_putn(b, chunk, k);
        n -= k;
    }
}

/* nobits 节不允许产生文件字节（D10；resb/align 填充除外，已特殊处理）。 */
static bool check_nobits_write(Asm *a, int line, int col) {
    if (a->pass == 2 && a->secs[a->cur].type == LANG_SEC_NOBITS) {
        diag_error_c_at("AS126", a->file, line, col,
                        "cannot emit data in nobits section '%s'",
                        a->secs[a->cur].name);
        return false;
    }
    return true;
}

/* 数据伪指令：引号记号（单双引号等价）按字节串写出，宽度 > 1 时零填充
 * 到元素宽度的整数倍（`dw 'abc'` → 61 62 63 00，与 NASM 一致）；
 * 其余操作数是表达式，其中多字节字符常量按小端打包为整数（ADR-0031 D7）。 */
static bool asm_data(Asm *a, const LangIrStmt *s, size_t body, const char *dir,
                     int width) {
    Slice *slices = NULL;
    size_t count = 0;

    /* 空 Dx 声明（ADR-0168 D1）：NASM 3.02 接受、产 0 字节、只发 db-empty
     * warning。等价空语句——不写字节、不抬 max_align、不动 seen_stmt。 */
    if (body >= s->n) {
        return true;
    }
    if (!split_operands(a, s->v, s->n, body, s->line, s->col, &slices,
                        &count)) {
        return false;
    }
    int  sec = sec_current(a);
    if (!check_nobits_write(a, s->line, s->col)) {
        free(slices);
        return false;
    }
    /* 元素宽度就是本节的天然对齐（ADR-0031 D6）：`dq` 抬到 8、`dd` 抬到
     * 4……否则 elf64 的 sh_addralign 会停在 1，`dq`/`vmovdqa` 可能落不到
     * 自然边界上。字符串按字节写，不抬（宽度 1）。 */
    if ((uint64_t)width > a->secs[sec].max_align) {
        a->secs[sec].max_align = (uint64_t)width;
    }
    bool ok = true;
    for (size_t k = 0; ok && k < count; k++) {
        const LangTok *first = &s->v[slices[k].start];
        size_t         start = slices[k].start;
        size_t         len = slices[k].len;
        bool           wrap = false;
        if (slices[k].len == 1 && first->kind == LANG_TOK_STRING) {
            unsigned char *str = NULL;
            size_t         n = 0;
            char           quote = 0;
            if (!decode_quoted(a, first, &str, &n, &quote)) {
                ok = false;
                break;
            }
            /* 宽度 > 1：整元素对齐，尾部零填充（NASM 的 `dw 'abc'`
             * 写 4 字节）。空串不产生字节、也不填充。 */
            size_t pad = 0;
            if (n > 0 && width > 1) {
                pad = ((n + (size_t)width - 1) / (size_t)width) *
                          (size_t)width -
                      n;
            }
            if (a->pass == 1) {
                a->secs[sec].size += (uint64_t)(n + pad);
            } else if (n > 0) {
                sbuf_putn(&a->secs[sec].bytes, (const char *)str, n);
                if (pad) {
                    sbuf_fill(&a->secs[sec].bytes, 0, (uint64_t)pad);
                }
            }
            free(str);
            continue;
        }
        /* `trunc(<expr>)`（ADR-0061）：剥一层壳，内部按**原有**表达式解析。
         * 只认「首记号是 trunc + 次记号是 `(`」这一种形状，别的一律原样交给
         * 解析器——`db foo(1)` 因此仍报 AS013，特例不会扩散成通用函数支持。
         * 配对的 `)` 必须是操作数末尾：允许 `trunc(ch) + 1` 就等于允许表达式
         * 级函数，那要动解析器并推翻 AS013 的立场（ADR-0061 D1）。 */
        while (len >= 2 && s->v[start].kind == LANG_TOK_IDENT &&
               strcasecmp(s->v[start].text, "trunc") == 0 &&
               is_punct(&s->v[start + 1], "(")) {
            /* 循环剥离而不是 if：`trunc(trunc(x))` 合法（同宽度截两次，
             * 等价一次），内层若不再剥就会被表达式解析器当函数调用报
             * AS013——那是给 `db foo(1)` 准备的错，不该落到这里。 */
            const LangTok *mark = &s->v[start];
            size_t depth = 0;
            size_t close = 0;
            bool   closed = false;
            for (size_t j = start + 1; j < start + len; j++) {
                if (is_punct(&s->v[j], "(")) {
                    depth++;
                } else if (is_punct(&s->v[j], ")") && depth > 0 &&
                           --depth == 0) {
                    close = j;
                    closed = true;
                    break;
                }
            }
            if (closed && close != start + len - 1) {
                diag_error_c_at("AS239", a->file, mark->line, mark->col,
                                "'trunc(...)' must span the whole data "
                                "operand; write trunc(expr + n)");
                ok = false;
                break;
            }
            if (closed) {
                size_t ilen = close - (start + 2);
                size_t d2 = 0;
                bool   many = (ilen == 0);
                for (size_t j = start + 2; !many && j < close; j++) {
                    if (is_punct(&s->v[j], "(")) {
                        d2++;
                    } else if (is_punct(&s->v[j], ")") && d2 > 0) {
                        d2--;
                    } else if (d2 == 0 && is_punct(&s->v[j], ",")) {
                        many = true; /* 顶层逗号 → 多于一个参数 */
                    }
                }
                if (many) {
                    diag_error_c_at("AS239", a->file, mark->line, mark->col,
                                    "'trunc' requires exactly one operand");
                    ok = false;
                    break;
                }
                if (s->v[start + 2].kind == LANG_TOK_STRING) {
                    diag_error_c_at("AS239", a->file, mark->line, mark->col,
                                    "'trunc' requires a numeric operand");
                    ok = false;
                    break;
                }
                start += 2;
                len = ilen;
                wrap = true;
            }
        }
        if (a->pass == 1) {
            a->secs[sec].size += (uint64_t)width;
            continue;
        }
        const LangTok *merged = NULL;
        size_t         m = 0;
        bool           merged_owned = false;
        if (!merge_local_refs(a, s->v + start, len, &merged, &m,
                              &merged_owned)) {
            ok = false;
            break;
        }
        LangExpr *expr = NULL;
        bool      pe = asm_parse_expr(a, merged, m, &expr);
        if (merged_owned) {
            free((void *)merged);
        }
        if (!pe) {
            ok = false;
            break;
        }
        ok = emit_data_value(a, expr, width, dir, s->line, s->col, wrap);
        lang_expr_free(expr);
    }
    free(slices);
    return ok;
}

/* `incbin "file"[, skip[, count]]`（TC-121 / ADR-0085，仅 NASM 方言）。
 *
 * 与 NASM 的 I_INCBIN 不同，这里在汇编层直接读文件：预处理器已经把源文件
 * 展开完了，`--frontend=lang` 的输入可能根本没走过 %pathsearch。skip/count
 * 必须在布局期求值（NASM 也把它们标成 critical），第一趟只算长度、第二趟
 * 才读字节。文件先按字面路径找，再依次试 -I 目录；-M 依赖表不含被嵌文件
 * （ADR-0085 D8 的登记偏离）。 */
static bool asm_incbin(Asm *a, const LangIrStmt *s, size_t body) {
    if (body >= s->n) {
        diag_error_c_at("AS250", a->file, s->line, s->col,
                        "incbin requires a quoted file name");
        return false;
    }
    Slice *slices = NULL;
    size_t count = 0;
    if (!split_operands(a, s->v, s->n, body, s->line, s->col, &slices,
                        &count)) {
        return false;
    }
    bool ok = true;
    if (count < 1 || count > 3) {
        diag_error_c_at("AS250", a->file, s->line, s->col,
                        "incbin takes a file name and at most two numbers");
        ok = false;
        goto done_slices;
    }
    const LangTok *fn = &s->v[slices[0].start];
    if (slices[0].len != 1 || fn->kind != LANG_TOK_STRING) {
        diag_error_c_at("AS250", a->file, fn->line, fn->col,
                        "incbin expects a quoted file name");
        ok = false;
        goto done_slices;
    }
    unsigned char *raw = NULL;
    size_t raw_n = 0;
    char quote = 0;
    if (!decode_quoted(a, fn, &raw, &raw_n, &quote)) {
        ok = false;
        goto done_slices;
    }
    if (!raw_n || memchr(raw, 0, raw_n)) {
        free(raw);
        diag_error_c_at("AS250", a->file, fn->line, fn->col,
                        "incbin file name must be a non-empty string "
                        "without NUL bytes");
        ok = false;
        goto done_slices;
    }
    char *name = (char *)xmalloc(raw_n + 1);
    memcpy(name, raw, raw_n);
    name[raw_n] = '\0';
    free(raw);

    int64_t skip = 0;
    int64_t want = -1;
    for (size_t k = 1; ok && k < count; k++) {
        LangExpr *e = NULL;
        if (!asm_parse_expr(a, s->v + slices[k].start,
                                    slices[k].len, &e)) {
            ok = false;
            break;
        }
        const char *bad = first_unresolved(a, e);
        if (bad) {
            diag_error_c_at("AS251", a->file, e->line, e->col,
                            "incbin skip/count must be computable at layout "
                            "time; '%s' is not defined yet", bad);
            ok = false;
        } else {
            int64_t v = 0;
            if (!asm_eval(a, e, &v, REF_ACC_ADDR)) {
                ok = false;
            } else if (v < 0) {
                diag_error_c_at("AS251", a->file, e->line, e->col,
                                "incbin skip/count cannot be negative (%lld)",
                                (long long)v);
                ok = false;
            } else if (k == 1) {
                skip = v;
            } else {
                want = v;
            }
        }
        lang_expr_free(e);
    }

    FILE *f = NULL;
    if (ok) {
        f = fopen(name, "rb");
        for (int i = 0; !f && i < a->n_include_dirs; i++) {
            size_t len = strlen(a->include_dirs[i]) + 1 + raw_n + 1;
            char  *cand = (char *)xmalloc(len);
            snprintf(cand, len, "%s/%s", a->include_dirs[i], name);
            f = fopen(cand, "rb");
            free(cand);
        }
        if (!f) {
            diag_error_c_at("AS252", a->file, fn->line, fn->col,
                            "cannot open incbin file '%s'", name);
            ok = false;
        }
    }
    free(name);

    if (ok) {
        if (fseek(f, 0, SEEK_END) != 0) {
            diag_error_c_at("AS252", a->file, fn->line, fn->col,
                            "cannot determine size of incbin file");
            ok = false;
        } else {
            long whole = ftell(f);
            if (whole < 0) {
                diag_error_c_at("AS252", a->file, fn->line, fn->col,
                                "cannot determine size of incbin file");
                ok = false;
            } else {
                uint64_t len = 0;
                if (skip < (int64_t)whole) {
                    uint64_t avail = (uint64_t)whole - (uint64_t)skip;
                    len = (want >= 0 && (uint64_t)want < avail)
                              ? (uint64_t)want
                              : avail;
                }
                int sec = sec_current(a);
                if (!check_nobits_write(a, fn->line, fn->col)) {
                    ok = false;
                } else {
                    if (a->pass == 1) {
                        a->secs[sec].size += len;
                    } else if (len > 0) {
                        unsigned char *buf = (unsigned char *)xmalloc((size_t)len);
                        if (fseek(f, (long)skip, SEEK_SET) != 0 ||
                            fread(buf, 1, (size_t)len, f) != len) {
                            diag_error_c_at("AS252", a->file, fn->line, fn->col,
                                            "cannot read incbin file");
                            ok = false;
                        } else {
                            sbuf_putn(&a->secs[sec].bytes, (const char *)buf,
                                      (size_t)len);
                        }
                        free(buf);
                    }
                }
            }
        }
        fclose(f);
    }

done_slices:
    free(slices);
    return ok;
}

/* resb/resw/resd/resq：预留指定数量的零字节；数量必须是第一趟可确定
 * 的常量表达式（不含符号与 $）。 */
static int res_width(const char *head) {
    switch (head[3] | 0x20) {
    case 'b':
        return 1;
    case 'w':
        return 2;
    case 'd':
        return 4;
    default:
        return 8; /* q */
    }
}

static bool is_res_directive(const char *head) {
    return strcasecmp(head, "resb") == 0 || strcasecmp(head, "resw") == 0 ||
           strcasecmp(head, "resd") == 0 || strcasecmp(head, "resq") == 0;
}

static bool asm_res(Asm *a, const LangIrStmt *s, size_t body, const char *dir,
                    int width) {
    if (body >= s->n) {
        diag_error_c_at("AS128", a->file, s->line, s->col,
                        "%s requires a count",
                        dir);
        return false;
    }
    LangExpr *expr = NULL;
    if (!asm_parse_expr(a, s->v + body, s->n - body, &expr)) {
        return false;
    }
    if (expr_has_symbol(a, expr)) {
        diag_error_c_at("AS129", a->file, s->line, s->col,
                        "%s count must be a constant expression", dir);
        lang_expr_free(expr);
        return false;
    }
    int64_t count;
    bool    ok = asm_eval(a, expr, &count, REF_ACC_ADDR);
    lang_expr_free(expr);
    if (!ok) {
        return false;
    }
    if (count < 0) {
        diag_error_c_at("AS130", a->file, s->line, s->col,
                        "negative %s count",
                        dir);
        return false;
    }
    if ((uint64_t)count > UINT64_MAX / (uint64_t)width) {
        diag_error_c_at("AS131", a->file, s->line, s->col,
                        "%s count is too large",
                        dir);
        return false;
    }
    uint64_t total = (uint64_t)count * (uint64_t)width;
    if (a->struc_depth > 0) {
        /* 绝对偏移上下文：只推进计数器，不碰段（NASM 的绝对段语义）。 */
        a->struc[a->struc_depth - 1].off += (int64_t)total;
        return true;
    }
    int      sec = sec_current(a);
    if (a->pass == 1) {
        a->secs[sec].size += total;
    } else if (total > 0 && a->secs[sec].type != LANG_SEC_NOBITS) {
        sbuf_fill(&a->secs[sec].bytes, 0, total);
    }
    return true;
}

/* align/alignb <n>[, <fill>]：按段内偏移对齐到 2 的幂。
 * NASM 的 `align` 默认填 0x90（standard.mac 默认参数是 nop），`alignb`
 * 默认填 0（走 resb）；第二参数都按同一套指令/数值形态解释。 */
static bool asm_align_ex(Asm *a, const LangIrStmt *s, size_t body,
                         bool zero_fill) {
    if (body >= s->n) {
        diag_error_c_at("AS132", a->file, s->line, s->col,
                        "align requires an alignment");
        return false;
    }
    Slice *slices = NULL;
    size_t count = 0;
    if (!split_operands(a, s->v, s->n, body, s->line, s->col, &slices,
                        &count)) {
        return false;
    }
    if (count > 2) {
        diag_error_c_at("AS133", a->file, s->line, s->col,
                        "align takes at most two operands");
        free(slices);
        return false;
    }
    LangExpr *nexpr = NULL;
    LangExpr *fexpr = NULL;
    bool      ok = false;

    if (!asm_parse_expr(a, s->v + slices[0].start,
                                slices[0].len, &nexpr)) {
        goto done;
    }
    if (expr_has_symbol(a, nexpr)) {
        diag_error_c_at("AS134", a->file, s->line, s->col,
                        "align argument must be a constant power of two");
        goto done;
    }
    int64_t n;
    if (!asm_eval(a, nexpr, &n, REF_ACC_ADDR)) {
        goto done;
    }
    if (n <= 0 || (n & (n - 1)) != 0) {
        diag_error_c_at("AS135", a->file, s->line, s->col,
                        "align argument must be a positive power of two");
        goto done;
    }

    /* NASM 的 `align` 默认第二参数是 nop（填 0x90），`alignb` 走 resb（填 0）。 */
    int64_t fill = zero_fill ? 0 : (a->nasm ? 0x90 : 0);
    if (count == 2) {
        size_t fstart = slices[1].start;
        size_t flen = slices[1].len;
        bool   taken = false;
        /* NASM 写法 `align 16, db 0` / `align 16, nop`：第二参数是**指令**，
         * 不是数值。只认这两种（其余指令形式的填充不做）。 */
        if (a->nasm && flen > 0 && s->v[fstart].kind == LANG_TOK_IDENT) {
            const char *w = s->v[fstart].text;
            if (strcasecmp(w, "nop") == 0) {
                fill = 0x90;
                taken = true;
            } else if (strcasecmp(w, "db") == 0) {
                fstart++;
                flen--;
            }
        }
        if (!taken) {
            if (!asm_parse_expr(a, s->v + fstart, flen,
                                        &fexpr)) {
                goto done;
            }
            if (!eval_maybe_symbol(a, fexpr, &fill, REF_ACC_ADDR)) {
                goto done;
            }
            if (a->pass == 2 && !value_fits(fill, 8, false)) {
                diag_error_c_at("AS136", a->file, s->line, s->col,
                                "align fill value %" PRId64
                                " out of range for byte",
                                fill);
                goto done;
            }
        }
    }

    /* alignb 在 struc 里展开成 resb（ADR-0080 D7）：只推进绝对偏移，
     * 不碰当前节、`max_align` 与填充字节。 */
    if (a->struc_depth > 0) {
        if (!zero_fill) {
            diag_error_c_at("AS247", a->file, s->line, s->col,
                            "align inside a struc would emit bytes");
            goto done;
        }
        int64_t  cur = a->struc[a->struc_depth - 1].off;
        uint64_t mod = (uint64_t)(((cur % n) + n) % n);
        a->struc[a->struc_depth - 1].off +=
            (int64_t)(((uint64_t)n - mod) % (uint64_t)n);
        ok = true;
        goto done;
    }

    int      sec = sec_current(a);
    if ((uint64_t)n > a->secs[sec].max_align) {
        a->secs[sec].max_align = (uint64_t)n;
    }
    uint64_t off =
        (a->pass == 1) ? a->secs[sec].size : a->secs[sec].bytes.len;
    uint64_t align = (uint64_t)n;
    uint64_t pad = (align - off % align) % align;
    if (a->pass == 1) {
        a->secs[sec].size += pad;
    } else if (pad > 0 && a->secs[sec].type != LANG_SEC_NOBITS) {
        sbuf_fill(&a->secs[sec].bytes, (unsigned char)fill, pad);
    }
    ok = true;

done:
    lang_expr_free(nexpr);
    lang_expr_free(fexpr);
    free(slices);
    return ok;
}

static bool asm_align(Asm *a, const LangIrStmt *s, size_t body) {
    return asm_align_ex(a, s, body, false);
}

static bool asm_alignb(Asm *a, const LangIrStmt *s, size_t body) {
    return asm_align_ex(a, s, body, true);
}

/* sectalign <n>：只抬当前节的声明对齐，不生成字节。
 * `on`/`off` 是 NASM 标准宏吃掉的开关（控制 align 是否顺带 sectalign）；
 * tatum 的 align 不顺带，所以这里接受但不改变行为（ADR-0080 D7）。 */
static bool asm_sectalign(Asm *a, const LangIrStmt *s, size_t body) {
    if (body >= s->n) {
        diag_error_c_at("AS248", a->file, s->line, s->col,
                        "sectalign requires an alignment");
        return false;
    }
    const LangTok *first = &s->v[body];
    if (first->kind == LANG_TOK_IDENT &&
        (strcasecmp(first->text, "on") == 0 ||
         strcasecmp(first->text, "off") == 0)) {
        a->seen_stmt = true;
        return true;
    }

    LangExpr *e = NULL;
    bool      ok = false;
    if (!asm_parse_expr(a, s->v + body, s->n - body, &e)) {
        goto done;
    }
    if (expr_has_symbol(a, e)) {
        diag_error_c_at("AS248", a->file, s->line, s->col,
                        "segment alignment must be a constant power of two");
        goto done;
    }
    int64_t n;
    if (!asm_eval(a, e, &n, REF_ACC_ADDR)) {
        goto done;
    }
    if (n <= 0 || (n & (n - 1)) != 0) {
        diag_error_c_at("AS248", a->file, s->line, s->col,
                        "segment alignment '%" PRId64 "' is not power of two",
                        n);
        goto done;
    }
    int sec = sec_current(a);
    if ((uint64_t)n > a->secs[sec].attr_align) {
        a->secs[sec].attr_align = (uint64_t)n;
    }
    a->secs[sec].attrs_declared = true;
    ok = true;

done:
    lang_expr_free(e);
    return ok;
}

/* ---------------- float / double ---------------- */

/* 把浮点字面量原文转换为 IEEE 位模式；接受可带一元 + 或 - 的字面量。
 * 其他表达式按整数位模式求值（与 NASM 的整数位模式写法一致），此时
 * 浮点字面量出现在表达式中会由 asm_eval 报错。 */
/* NASM 3.02 的 fp_formats[FLOAT_8/FLOAT_16]（ADR-0087 D2）：
 * 8 位 = exp4/mant3/bias7，16 位 = exp5/mant10/bias15，均为隐含 1。
 * 按 4/11 位有效位做一次 round-half-even 舍入（ADR-0088 D1，取代
 * ADR-0087 D3 的 ties-down），再处理规格化/非规格化/溢出。上界中点
 * clamp 到 maxfinite（ADR-0088 D2）。 */
static bool nasm_small_float_bits(Asm *a, const LangExpr *lit, double d,
                                  int width, uint64_t *out) {
    const int mbits = width == 1 ? 3 : 10;
    const int ebits = width == 1 ? 4 : 5;
    const int bias = (1 << (ebits - 1)) - 1;
    const int maxfield = (1 << ebits) - 1;
    const int prec = width == 1 ? 4 : 11;
    const uint64_t sign = signbit(d) ? (1ull << (mbits + ebits)) : 0;
    const double   absd = fabs(d);

    if (!isfinite(d)) {
        diag_error_c_at("AS254", a->file, lit->line, lit->col,
                        "floating-point literal '%s' cannot be parsed",
                        lit->u.text);
        return false;
    }
    if (absd == 0) {
        *out = sign;
        return true;
    }
    int    e = 0;
    double frac = frexp(absd, &e); /* absd = frac * 2^e, frac in [0.5,1) */
    e -= 1;                        /* absd = m2 * 2^e, m2 in [1,2) */
    double scaled = ldexp(frac * 2.0, prec - 1);
    uint64_t lo = (uint64_t)floor(scaled);
    double   rem = scaled - (double)lo;
    /* ADR-0088 D1：round-half-even（ties-to-even），取代 ties 向下。 */
    bool up = rem > 0.5 || (rem == 0.5 && (lo & 1));
    /* ADR-0088 D2：上界中点（如 dw 65520.0，maxfinite 与 Inf 的正中）
     * NASM 不进位、clamp 到 maxfinite；只有值严格超过 Inf 阈值才写 Inf。 */
    if (up && rem == 0.5 && e + bias + 1 >= maxfield &&
        absd < ldexp(1.0, bias + 1)) {
        up = false;
    }
    if (up) {
        lo++;
    }
    if (lo == (1ull << prec)) {
        lo >>= 1;
        e++;
    }
    int ef = e + bias;
    if (ef > maxfield) {
        *out = sign | ((uint64_t)maxfield << mbits); /* Inf 位模式 */
        return true;
    }
    if (ef <= 0) {
        double sub = ldexp(absd, bias + mbits - 1);
        uint64_t v = (uint64_t)floor(sub);
        double   rem2 = sub - (double)v;
        if (rem2 > 0.5 || (rem2 == 0.5 && (v & 1))) { /* ties-to-even */
            v++;
        }
        *out = sign | (v > (1ull << mbits) ? (1ull << mbits) : v);
        return true;
    }
    uint64_t mant = lo >> (prec - 1 - mbits);
    *out = sign | ((uint64_t)ef << mbits) | (mant & ((1ull << mbits) - 1));
    return true;
}

static bool eval_float_bits(Asm *a, const LangExpr *e, int width,
                            uint64_t *out) {
    if (lang_fmt_is_obj(a->format) && expr_has_symbol(a, e)) {
        diag_error_c_at("AS137", a->file, e->line, e->col,
                        "symbol reference is not allowed in float/double "
                        "initializers");
        return false;
    }
    const LangExpr *lit = e;
    bool            neg = false;

    if (lit->kind == LANG_EXPR_UNARY &&
        (strcmp(lit->u.unary.op, "+") == 0 ||
         strcmp(lit->u.unary.op, "-") == 0)) {
        neg = strcmp(lit->u.unary.op, "-") == 0;
        lit = lit->u.unary.operand;
    }

    if (lit->kind == LANG_EXPR_FLOAT) {
        char *end = NULL;
        errno = 0;
        if (width == 1 || width == 2) {
            double d = strtod(lit->u.text, &end);
            if (end == lit->u.text || *end != '\0' || errno == ERANGE) {
                diag_error_c_at("AS254", a->file, lit->line, lit->col,
                                "floating-point constant '%s' cannot be "
                                "parsed", lit->u.text);
                return false;
            }
            if (neg) {
                d = -d;
            }
            return nasm_small_float_bits(a, lit, d, width, out);
        } else if (width == 4) {
            float f = strtof(lit->u.text, &end);
            if (end == lit->u.text || *end != '\0' || errno == ERANGE ||
                !(f <= FLT_MAX && f >= -FLT_MAX)) {
                diag_error_c_at("AS138", a->file, lit->line, lit->col,
                                "floating-point constant '%s' out of range for "
                                "float",
                                lit->u.text);
                return false;
            }
            if (neg) {
                f = -f;
            }
            uint32_t u;
            memcpy(&u, &f, sizeof u);
            *out = u;
        } else {
            double d = strtod(lit->u.text, &end);
            if (end == lit->u.text || *end != '\0' || errno == ERANGE ||
                !(d <= DBL_MAX && d >= -DBL_MAX)) {
                diag_error_c_at("AS139", a->file, lit->line, lit->col,
                                "floating-point constant '%s' out of range for "
                                "double",
                                lit->u.text);
                return false;
            }
            if (neg) {
                d = -d;
            }
            uint64_t u;
            memcpy(&u, &d, sizeof u);
            *out = u;
        }
        return true;
    }

    int64_t v;
    if (!asm_eval(a, e, &v, REF_ACC_ADDR)) {
        return false;
    }
    *out = width == 4 ? (uint32_t)v : (uint64_t)v;
    return true;
}

static bool eval_float_operand(Asm *a, const LangTok *v, size_t n, int width,
                               uint64_t *out) {
    const LangTok *merged = NULL;
    size_t         m = 0;
    bool           merged_owned = false;

    if (!merge_local_refs(a, v, n, &merged, &m, &merged_owned)) {
        return false;
    }
    LangExpr *expr = NULL;
    bool      ok = asm_parse_expr(a, merged, m, &expr);
    if (merged_owned) {
        free((void *)merged);
    }
    if (!ok) {
        return false;
    }
    ok = eval_float_bits(a, expr, width, out);
    lang_expr_free(expr);
    return ok;
}

static void emit_raw(Asm *a, uint64_t bits, int width) {
    SBuf *bytes = &a->secs[a->cur].bytes;
    for (int k = 0; k < width; k++) {
        sbuf_putc(bytes, (char)((bits >> (8 * k)) & 0xFF));
    }
}

static bool asm_float_data(Asm *a, const LangIrStmt *s, size_t body, int width,
                           const char *dir) {
    Slice *slices = NULL;
    size_t count = 0;

    if (body >= s->n) {
        diag_error_c_at("AS127", a->file, s->line, s->col,
                        "%s requires at least one operand", dir);
        return false;
    }
    if (!split_operands(a, s->v, s->n, body, s->line, s->col, &slices,
                        &count)) {
        return false;
    }
    int sec = sec_current(a);
    if (!check_nobits_write(a, s->line, s->col)) {
        free(slices);
        return false;
    }
    /* 与 db/dw/dd/dq 同一条规则（ADR-0031 D6）：float/double 抬到 4/8。 */
    if ((uint64_t)width > a->secs[sec].max_align) {
        a->secs[sec].max_align = (uint64_t)width;
    }
    if (a->pass == 1) {
        a->secs[sec].size += (uint64_t)(count * (size_t)width);
    } else {
        for (size_t k = 0; k < count; k++) {
            uint64_t bits;
            if (!eval_float_operand(a, s->v + slices[k].start,
                                    slices[k].len, width, &bits)) {
                free(slices);
                return false;
            }
            emit_raw(a, bits, width);
        }
    }
    free(slices);
    return true;
}

/* ================================================================
 * org 与 section
 * ================================================================ */

static bool asm_org(Asm *a, const LangIrStmt *s, size_t body) {
    /* 空 org（ADR-0168 D2）：NASM 3.02 把它当「多行宏没取 0 参数」的
     * warning，等价空语句——不设 origin、不置 seen_org、不检查首条语句。 */
    if (body >= s->n) {
        return true;
    }
    if (lang_fmt_is_obj(a->format)) {
        diag_error_c_at("AS140", a->file, s->line, s->col,
                        "org requires flat binary output");
        return false;
    }
    if (a->pass == 2) {
        return true; /* org 已在第一趟处理 */
    }
    if (a->seen_org) {
        diag_error_c_at("AS141", a->file, s->line, s->col,
                        "duplicate org directive");
        return false;
    }
    if (a->seen_stmt) {
        diag_error_c_at("AS142", a->file, s->line, s->col,
                        "org must be the first assembly statement");
        return false;
    }
    LangExpr *expr = NULL;
    if (!asm_parse_expr(a, s->v + body, s->n - body, &expr)) {
        return false;
    }
    if (expr_has_symbol(a, expr)) {
        diag_error_c_at("AS144", a->file, s->line, s->col,
                        "org requires a constant expression");
        lang_expr_free(expr);
        return false;
    }
    int64_t val;
    bool    ok = asm_eval(a, expr, &val, REF_ACC_ADDR);
    lang_expr_free(expr);
    if (!ok) {
        return false;
    }
    a->org_base = (uint64_t)val;
    a->seen_org = true;
    return true;
}

/* 解析单个属性切片：exec/write/alloc/progbits/nobits 或 align=N。 */
static bool parse_sec_attr(Asm *a, const LangTok *v, size_t n,
                           LangSecType *type, uint32_t *flags, uint64_t *align,
                           bool *seen_type, bool *seen_align, bool *seen_exec,
                           bool *seen_write, bool *seen_alloc, int line,
                           int col) {
    if (n == 1 && v[0].kind == LANG_TOK_IDENT) {
        const char *t = v[0].text;
        if (strcasecmp(t, "exec") == 0) {
            if (*seen_exec) {
                goto dup;
            }
            *seen_exec = true;
            *flags |= ELF64_SHF_EXECINSTR;
            return true;
        }
        if (strcasecmp(t, "write") == 0) {
            if (*seen_write) {
                goto dup;
            }
            *seen_write = true;
            *flags |= ELF64_SHF_WRITE;
            return true;
        }
        if (strcasecmp(t, "alloc") == 0) {
            if (*seen_alloc) {
                goto dup;
            }
            *seen_alloc = true;
            *flags |= ELF64_SHF_ALLOC;
            return true;
        }
        if (strcasecmp(t, "progbits") == 0 || strcasecmp(t, "nobits") == 0) {
            if (*seen_type) {
                diag_error_c_at("AS145", a->file, line, col,
                                "section type attributes 'progbits' and "
                                "'nobits' are mutually exclusive");
                return false;
            }
            *seen_type = true;
            *type = strcasecmp(t, "progbits") == 0 ? LANG_SEC_PROGBITS
                                                   : LANG_SEC_NOBITS;
            return true;
        }
        diag_error_c_at("AS146", a->file, line, col,
                        "unknown section attribute '%s'",
                        v[0].text);
        return false;
    }
    if (n == 3 && v[0].kind == LANG_TOK_IDENT &&
        strcasecmp(v[0].text, "align") == 0 && is_punct(&v[1], "=") &&
        v[2].kind == LANG_TOK_NUMBER) {
        if (*seen_align) {
            goto dup;
        }
        int64_t av;
        if (!lang_parse_int(v[2].text, &av) || av <= 0 || (av & (av - 1)) != 0) {
            diag_error_c_at("AS147", a->file, line, col,
                            "section align must be a positive power of two");
            return false;
        }
        *seen_align = true;
        *align = (uint64_t)av;
        return true;
    }
    diag_error_c_at("AS146", a->file, line, col, "unknown section attribute");
    return false;
dup:
    diag_error_c_at("AS148", a->file, line, col, "duplicate section attribute '%s'",
                    v[0].text);
    return false;
}

static bool asm_section(Asm *a, const LangIrStmt *s, size_t body) {
    const LangTok *v = s->v;
    size_t         n = s->n;
    char           namebuf[256];
    const char    *name = NULL;

    if (body < n && v[body].kind == LANG_TOK_IDENT) {
        name = v[body].text;
        body++;
    } else if (body + 1 < n && is_punct(&v[body], ".") &&
               v[body + 1].kind == LANG_TOK_IDENT) {
        snprintf(namebuf, sizeof namebuf, ".%s", v[body + 1].text);
        name = namebuf;
        body += 2;
    } else {
        diag_error_c_at("AS149", a->file, s->line, s->col,
                        "section requires a name");
        return false;
    }

    LangSecType atype;
    uint32_t    aflags;
    uint64_t    aalign;
    sec_default_attrs(name, &atype, &aflags, &aalign);
    if (a->nasm && a->format == LANG_FMT_BIN) {
        /* ADR-0082 D3：NASM bin 的节默认对齐恒为 4，不再用对象格式的
         * `.text`=16 / `.data`=8；`.bss` 仍为 nobits。 */
        atype = strcmp(name, ".bss") == 0 ? LANG_SEC_NOBITS
                                          : LANG_SEC_PROGBITS;
        aflags = ELF64_SHF_ALLOC;
        if (strcmp(name, ".data") == 0 || strcmp(name, ".bss") == 0) {
            aflags |= ELF64_SHF_WRITE;
        } else if (strcmp(name, ".text") == 0) {
            aflags |= ELF64_SHF_EXECINSTR;
        }
        aalign = 4;
    }
    bool has_attrs = body < n && is_punct(&v[body], "(");
    bool attrs_nasm = false;
    bool align_declared = false;
    /* NASM 的属性写法是空格分隔、无括号：`section .text align=16 progbits`
     * （ADR-0074 D3）。bin 格式下 `align=` 按 ADR-0082 D3 生效。 */
    if (a->nasm && !has_attrs && body < n) {
        bool seen_type = false, seen_align = false;
        bool seen_exec = false, seen_write = false, seen_alloc = false;
        bool ook = true;
        while (ook && body < n) {
            if (v[body].kind == LANG_TOK_IDENT &&
                strcasecmp(v[body].text, "align") == 0 && body + 1 < n &&
                is_punct(&v[body + 1], "=")) {
                LangExpr *e = NULL;
                size_t    used = 0;
                if (!lang_parse_expr_prefix(a->file, v + body + 2,
                                            n - body - 2, &e, &used)) {
                    return false;
                }
                int64_t av = 0;
                ook = asm_eval(a, e, &av, REF_ACC_ADDR);
                lang_expr_free(e);
                if (ook && (av <= 0 || (av & (av - 1)) != 0)) {
                    diag_error_c_at("AS147", a->file, v[body].line,
                                    v[body].col,
                                    "section align must be a positive power "
                                    "of two");
                    ook = false;
                }
                if (ook) {
                    if (seen_align) {
                        diag_error_c_at("AS148", a->file, v[body].line,
                                        v[body].col,
                                        "duplicate section attribute 'align'");
                        ook = false;
                    } else {
                        seen_align = true;
                        aalign = (uint64_t)av;
                    }
                }
                body += 2 + used;
                continue;
            }
            if (v[body].kind == LANG_TOK_IDENT) {
                ook = parse_sec_attr(a, &v[body], 1, &atype, &aflags, &aalign,
                                     &seen_type, &seen_align, &seen_exec,
                                     &seen_write, &seen_alloc, v[body].line,
                                     v[body].col);
                body++;
                continue;
            }
            diag_error_c_at("AS153", a->file, v[body].line, v[body].col,
                            "unexpected token after section name");
            ook = false;
        }
        if (!ook) {
            return false;
        }
        attrs_nasm = true;
        align_declared = seen_align;
    }
    if (has_attrs) {
        if (!lang_fmt_is_obj(a->format)) {
            diag_error_c_at("AS150", a->file, s->line, s->col,
                            "section attributes require an object format "
                            "(elf64, win64, macho64, elf32, win32 or macho32)");
            return false;
        }
        size_t close = body + 1;
        int    depth = 1;
        for (; close < n; close++) {
            if (is_punct(&v[close], "(")) {
                depth++;
            } else if (is_punct(&v[close], ")")) {
                if (--depth == 0) {
                    break;
                }
            }
        }
        if (close == n) {
            diag_error_c_at("AS151", a->file, s->line, s->col,
                            "unterminated section attribute list");
            return false;
        }
        Slice *slices = NULL;
        size_t count = 0;
        if (!split_operands(a, v, close, body + 1, s->line, s->col, &slices,
                            &count)) {
            return false;
        }
        bool seen_type = false, seen_align = false;
        bool seen_exec = false, seen_write = false, seen_alloc = false;
        bool ok = true;
        for (size_t k = 0; ok && k < count; k++) {
            ok = parse_sec_attr(a, v + slices[k].start, slices[k].len, &atype,
                                &aflags, &aalign, &seen_type, &seen_align,
                                &seen_exec, &seen_write, &seen_alloc, s->line,
                                s->col);
        }
        free(slices);
        if (!ok) {
            return false;
        }
        align_declared = seen_align;
        if (close + 1 != n) {
            diag_error_c_at("AS152", a->file, v[close + 1].line, v[close + 1].col,
                            "unexpected token after section attributes");
            return false;
        }
    } else if (!attrs_nasm && body != n) {
        diag_error_c_at("AS153", a->file, v[body].line, v[body].col,
                        "unexpected token after section name");
        return false;
    }

    bool nasm_bin = a->nasm && a->format == LANG_FMT_BIN;
    int idx = sec_find(a, name);
    if (idx < 0) {
        idx = sec_ensure(a, name);
        /* 对象格式走 D5 默认；NASM bin 也有自己的默认与显式 align=
         * （ADR-0082）。tatum 方言 bin 仍是纯切换。 */
        if (lang_fmt_is_obj(a->format) || nasm_bin) {
            a->secs[idx].type = atype;
            a->secs[idx].flags = aflags;
            a->secs[idx].attr_align = aalign;
            a->secs[idx].attrs_declared = has_attrs || attrs_nasm;
            a->secs[idx].align_declared = align_declared;
        }
    } else if (has_attrs || attrs_nasm) {
        /* nasm bin 的 .text 在 asm_init 里预建，第一次写 section .text
         * align=... 是声明属性而不是重复声明；真正的重复仍报 AS154。 */
        if (a->pass == 1 && (!nasm_bin || a->secs[idx].attrs_declared)) {
            diag_error_c_at("AS154", a->file, s->line, s->col,
                            "section '%s' attributes already declared", name);
            return false;
        }
        if (nasm_bin) {
            a->secs[idx].type = atype;
            a->secs[idx].flags = aflags;
            a->secs[idx].attr_align = aalign;
            a->secs[idx].attrs_declared = true;
            a->secs[idx].align_declared = align_declared;
        }
    }
    a->cur = idx;
    return true;
}

/* ================================================================
 * 两趟汇编
 * ================================================================ */

static void asm_init(Asm *a, const char *file, LangPool *pool,
                     int *branch_near, bool *failed_stmt,
                     LangAsmFormat format, int number_overflow, int max_rep,
                     int nasm, int asm86, int compat_asm86, int bin_gap_fill,
                     const char *const *include_dirs, int n_include_dirs) {
    a->file = file;
    a->pool = pool;
    a->secs = NULL;
    a->n_secs = 0;
    a->cap_secs = 0;
    a->cur = -1;
    a->org_base = 0;
    a->last_label = NULL;
    lang_symtab_init(&a->syms);
    a->equs = NULL; /* 新增字段必须在这里显式初始化：asm_init 不 memset，
                     * 松弛轮用的是栈上的 Asm（2026-11-23 踩过段错误） */
    a->n_equs = 0;
    a->cap_equs = 0;
    /* struc 一族的上下文（TC-109）：同上，不 memset 就必须逐个置初值，
     * 否则 struc_depth 是栈上垃圾值，`struc NAME` 会写穿 struc[] 数组。 */
    a->struc_depth = 0;
    a->in_istruc = false;
    a->istruc_name = NULL;
    a->istruc_base = 0;
    a->istruc_size = 0;
    a->istruc_start = 0;
    a->pass = 1;
    a->format = format;
    a->number_overflow = number_overflow;
    a->max_rep = max_rep > 0 ? max_rep : TATUM_DEFAULT_MAX_REP;
    a->nasm = nasm;
    a->asm86 = asm86;
    a->compat_asm86 = compat_asm86;
    a->bin_gap_fill = bin_gap_fill;
    a->asm86_branch = 0;
    a->asm86_no_width = 0;
    a->sym_w = NULL;
    a->n_sym_w = 0;
    a->cap_sym_w = 0;
    a->sym_far = NULL;
    a->n_sym_far = 0;
    a->cap_sym_far = 0;
    a->proc_depth = 0;
    a->proc_epoch = 0;
    a->lbl_epoch = NULL;
    a->n_lbl_epoch = 0;
    a->cap_lbl_epoch = 0;
    a->phase = NULL;
    a->n_phase = 0;
    a->cap_phase = 0;
    a->nop_after = 0;
    a->extra_nop = NULL;
    a->n_extra_nop = 0;
    a->cap_extra_nop = 0;
    a->default_mode = -1;
    a->include_dirs = include_dirs;
    a->n_include_dirs = n_include_dirs;
    /* 默认位宽随格式：32 位格式缺省 bits 32（与 NASM 的 elf32/win32/
     * macho32 一致），其余缺省 64。显式 `bits` 仍受上面的门控约束。 */
    a->bits = asm86 ? 16 : (lang_fmt_is_obj32(format) ? 32 : 64);
    /* ADR-0082 D2：NASM bin 解析器一开始就有空 .text 节，且它是当前节。
     * 这样「先写 .data 再写 .text」的输出顺序与 NASM 一致；空节不占
     * 文件字节，单节源码的产物不变。 */
    if (a->nasm && format == LANG_FMT_BIN) {
        a->cur = sec_ensure(a, ".text");
    }
    a->sym_order = NULL;
    a->n_sym_order = 0;
    a->cap_sym_order = 0;
    a->global_decls = NULL;
    a->extern_decls = NULL;
    a->n_globals = a->cap_globals = 0;
    a->n_externs = a->cap_externs = 0;
    a->type_decls = NULL;
    a->n_types = a->cap_types = 0;
    a->seen_org = false;
    a->seen_stmt = false;
    a->cpu_restricted = false;
    a->cpu_feat = cpu_feat_zero();
    a->cpu_name = "all";
    a->branch_near = branch_near;
    a->failed_stmt = failed_stmt;
    a->cur_index = 0;
    a->collect_branches = false;
    a->branches = NULL;
    a->n_branches = 0;
    a->cap_branches = 0;
    a->cur_override = 0;
    a->has_cur_override = false;
    a->rip_fixes = NULL;
    a->n_rip_fixes = 0;
    a->cap_rip_fixes = 0;
    a->want_list = false;
    a->list = NULL;
    a->xrefs = NULL;
    a->n_xrefs = 0;
    a->cap_xrefs = 0;
    a->xref_slots = NULL;
    a->xref_nbuckets = 0;
}

/* 释放节的汇编期重定位表（name 为 reloc_add 的副本）。 */
static void asm_dispose_relocs(Section *s) {
    for (size_t r = 0; r < s->n_relocs; r++) {
        free(s->relocs[r].name);
    }
    free(s->relocs);
    s->relocs = NULL;
    s->n_relocs = s->cap_relocs = 0;
}

static void asm_dispose(Asm *a) {
    for (size_t k = 0; k < a->n_secs; k++) {
        free(a->secs[k].name);
        sbuf_free(&a->secs[k].bytes);
        asm_dispose_relocs(&a->secs[k]);
    }
    free(a->secs);
    free(a->equs); /* 名字借用驻留池，只释放数组（ADR-0074 D3） */
    a->equs = NULL;
    a->n_equs = a->cap_equs = 0;
    free(a->sym_w); /* ASM86 宽度表：名字借用驻留池（ADR-0162） */
    a->sym_w = NULL;
    a->n_sym_w = a->cap_sym_w = 0;
    free(a->sym_far); /* ASM86 远近表：名字借用驻留池（ADR-0163） */
    a->sym_far = NULL;
    a->n_sym_far = a->cap_sym_far = 0;
    free(a->lbl_epoch); /* ASM86 相位：名字借用驻留池 */
    a->lbl_epoch = NULL;
    a->n_lbl_epoch = a->cap_lbl_epoch = 0;
    free(a->phase);
    a->phase = NULL;
    a->n_phase = a->cap_phase = 0;
    free(a->extra_nop);
    a->extra_nop = NULL;
    a->n_extra_nop = a->cap_extra_nop = 0;
    lang_symtab_free(&a->syms); /* last_label 借用池，不释放 */
    for (size_t k = 0; k < a->n_sym_order; k++) {
        free(a->sym_order[k].name);
    }
    free(a->sym_order);
    a->sym_order = NULL;
    a->n_sym_order = a->cap_sym_order = 0;
    for (size_t k = 0; k < a->n_globals; k++) {
        free(a->global_decls[k].name);
    }
    free(a->global_decls);
    a->global_decls = NULL;
    a->n_globals = a->cap_globals = 0;
    for (size_t k = 0; k < a->n_externs; k++) {
        free(a->extern_decls[k].name);
    }
    free(a->extern_decls);
    a->extern_decls = NULL;
    a->n_externs = a->cap_externs = 0;
    for (size_t k = 0; k < a->n_types; k++) {
        free(a->type_decls[k].name);
    }
    free(a->type_decls);
    a->type_decls = NULL;
    a->n_types = a->cap_types = 0;
    for (size_t k = 0; k < a->n_branches; k++) {
        lang_expr_free(a->branches[k].target);
    }
    free(a->branches);
    for (size_t k = 0; k < a->n_rip_fixes; k++) {
        lang_expr_free(a->rip_fixes[k].expr);
    }
    free(a->rip_fixes);
    for (size_t k = 0; k < a->n_xrefs; k++) {
        free(a->xrefs[k].name);
    }
    free(a->xrefs);
    a->xrefs = NULL;
    a->n_xrefs = a->cap_xrefs = 0;
    free(a->xref_slots); /* 名字归 xrefs[]，槽只存指针 */
    a->xref_slots = NULL;
    a->xref_nbuckets = 0;
    a->secs = NULL;
    a->n_secs = a->cap_secs = 0;
    a->last_label = NULL;
    a->branches = NULL;
    a->n_branches = a->cap_branches = 0;
    a->rip_fixes = NULL;
    a->n_rip_fixes = a->cap_rip_fixes = 0;
    a->want_list = false;
    a->list = NULL;
}

/* 在声明数组中查找（线性；声明数小）。 */
static bool decl_find(const DeclEntry *decls, size_t n, const char *name) {
    for (size_t i = 0; i < n; i++) {
        if (strcmp(decls[i].name, name) == 0) {
            return true;
        }
    }
    return false;
}

/* ADR-0089：下面两个 helper 在 asm_global_extern 之前定义，供 nasm 方言
 * 的 `name:type` 与 tatum 既有的 `type NAME KIND` 共用同一 TypeDecl 路径。 */
static const char *sym_type_name(LangSymType t);
static TypeDecl  *type_decl_find(TypeDecl *arr, size_t n, const char *name);

static const char *sym_attr_name(SymAttrKind kind, LangSymType type,
                                 LangSymVis vis) {
    switch (kind) {
    case SYM_ATTR_TYPE:
        return sym_type_name(type);
    case SYM_ATTR_BIND:
        return "weak";
    case SYM_ATTR_VIS:
        switch (vis) {
        case LANG_VIS_INTERNAL:  return "internal";
        case LANG_VIS_HIDDEN:    return "hidden";
        case LANG_VIS_PROTECTED: return "protected";
        default:                 return "default";
        }
    default:
        return "private_extern";
    }
}

/* 登记一条符号特殊属性（ADR-0046 / ADR-0089 / ADR-0093）。同一符号只允许
 * 一种属性：同值幂等，类型词之间冲突报 AS160，其余（跨种类或可见性不同）
 * 报 AS257。 */
static bool sym_attr_set(Asm *a, const LangTok *nm, const TypeDecl *val) {
    TypeDecl *dup = type_decl_find(a->type_decls, a->n_types, nm->text);
    if (dup) {
        bool same;
        if (dup->kind != val->kind) {
            same = false;
        } else {
            switch (val->kind) {
            case SYM_ATTR_TYPE:   same = dup->type == val->type; break;
            case SYM_ATTR_BIND:   same = dup->bind == val->bind; break;
            case SYM_ATTR_VIS:    same = dup->vis == val->vis; break;
            default:              same = true; break; /* PRIVEXT 幂等 */
            }
        }
        if (same) {
            return true; /* 重复声明同值幂等 */
        }
        if (dup->kind == SYM_ATTR_TYPE && val->kind == SYM_ATTR_TYPE) {
            diag_error_c_at("AS160", a->file, nm->line, nm->col,
                            "symbol '%s' already has type '%s'", nm->text,
                            sym_type_name(dup->type));
        } else {
            diag_error_c_at(
                "AS257", a->file, nm->line, nm->col,
                "symbol '%s' has inconsistent attributes '%s' and '%s'",
                nm->text,
                sym_attr_name(dup->kind, dup->type, dup->vis),
                sym_attr_name(val->kind, val->type, val->vis));
        }
        return false;
    }
    if (a->n_types == a->cap_types) {
        size_t ncap = a->cap_types ? a->cap_types * 2 : 8;
        a->type_decls = (TypeDecl *)xrealloc(
            a->type_decls, ncap * sizeof *a->type_decls);
        a->cap_types = ncap;
    }
    TypeDecl *d = &a->type_decls[a->n_types++];
    d->name = (char *)xmalloc(strlen(nm->text) + 1);
    strcpy(d->name, nm->text);
    d->line = nm->line;
    d->col = nm->col;
    d->kind = val->kind;
    d->type = val->type;
    d->bind = val->bind;
    d->vis = val->vis;
    return true;
}

/* ADR-0089 D2 / ADR-0093 D2：特殊词的可接受面按输出格式收口。
 * ELF32/64 收 function/data/object/notype（类型）、weak（绑定）、
 * hidden/protected/internal/default（可见性）与 gnu_ifunc（STT_GNU_IFUNC）；
 * COFF 只收 function；Mach-O 只收 private_extern。其余一律 AS255，不静默
 * 丢链接语义。`out` 只填 kind 与对应字段。 */
static bool nasm_parse_sym_attr(Asm *a, const LangTok *word,
                                const char *sym, TypeDecl *out) {
    bool elf = a->format == LANG_FMT_ELF64 || a->format == LANG_FMT_ELF32;
    bool coff = a->format == LANG_FMT_WIN64 || a->format == LANG_FMT_WIN32;

    out->kind = SYM_ATTR_TYPE;
    out->type = LANG_SYM_NOTYPE;
    out->bind = LANG_BIND_GLOBAL;
    out->vis = LANG_VIS_DEFAULT;

    if (elf) {
        if (strcasecmp(word->text, "function") == 0) {
            out->type = LANG_SYM_FUNC;
            return true;
        }
        if (strcasecmp(word->text, "data") == 0 ||
            strcasecmp(word->text, "object") == 0) {
            out->type = LANG_SYM_OBJECT;
            return true;
        }
        if (strcasecmp(word->text, "notype") == 0) {
            out->type = LANG_SYM_NOTYPE;
            return true;
        }
        if (strcasecmp(word->text, "gnu_ifunc") == 0) {
            out->type = LANG_SYM_IFUNC;
            return true;
        }
        if (strcasecmp(word->text, "weak") == 0) {
            out->kind = SYM_ATTR_BIND;
            out->bind = LANG_BIND_WEAK;
            return true;
        }
        if (strcasecmp(word->text, "hidden") == 0 ||
            strcasecmp(word->text, "protected") == 0 ||
            strcasecmp(word->text, "internal") == 0 ||
            strcasecmp(word->text, "default") == 0) {
            out->kind = SYM_ATTR_VIS;
            out->vis = strcasecmp(word->text, "hidden") == 0    ? LANG_VIS_HIDDEN
                       : strcasecmp(word->text, "protected") == 0
                           ? LANG_VIS_PROTECTED
                       : strcasecmp(word->text, "internal") == 0
                           ? LANG_VIS_INTERNAL
                           : LANG_VIS_DEFAULT;
            return true;
        }
    } else if (coff) {
        if (strcasecmp(word->text, "function") == 0) {
            out->type = LANG_SYM_FUNC;
            return true;
        }
    } else { /* macho32 / macho64 */
        if (strcasecmp(word->text, "private_extern") == 0) {
            out->kind = SYM_ATTR_PRIVEXT;
            return true;
        }
    }
    diag_error_c_at("AS255", a->file, word->line, word->col,
                    "unsupported special symbol type '%s' on '%s'",
                    word->text, sym);
    return false;
}

/* 登记一条 global/extern 声明；重复声明幂等。 */
static bool decl_add(Asm *a, const LangTok *t, bool is_global) {
    DeclEntry *arr = is_global ? a->global_decls : a->extern_decls;
    size_t    *np = is_global ? &a->n_globals : &a->n_externs;
    size_t    *cap = is_global ? &a->cap_globals : &a->cap_externs;
    if (decl_find(arr, *np, t->text)) {
        return true;
    }
    if (*np == *cap) {
        size_t ncap = *cap ? *cap * 2 : 8;
        arr = (DeclEntry *)xrealloc(arr, ncap * sizeof *arr);
        *cap = ncap;
        if (is_global) {
            a->global_decls = arr;
        } else {
            a->extern_decls = arr;
        }
    }
    arr[*np].name = (char *)xmalloc(strlen(t->text) + 1);
    strcpy(arr[*np].name, t->text);
    arr[*np].line = t->line;
    arr[*np].col = t->col;
    (*np)++;
    if (!is_global) {
        /* extern 即进符号表（SHN_UNDEF），即使从未被引用 */
        LangObjSym *rec = asm_sym_order_append(a, t->text);
        rec->section = -1;
        rec->global = true;
    }
    return true;
}

/* ADR-0089 D3：`--syntax=nasm` 对象格式下的符号列表。逗号或空白都可分隔，
 * 每项形如 `name` / `name:type`；末尾空冒号按无类型。 */
static bool asm_global_extern_nasm_obj(Asm *a, const LangIrStmt *s,
                                       size_t body, bool is_global) {
    const LangTok *merged = NULL;
    size_t         m = 0;
    bool           merged_owned = false;
    bool           ok = true;
    if (!merge_local_refs(a, s->v + body, s->n - body, &merged, &m,
                          &merged_owned)) {
        return false;
    }
    size_t i = 0;
    while (ok && i < m) {
        if (is_punct(&merged[i], ",")) {
            i++;
            continue;
        }
        if (merged[i].kind != LANG_TOK_IDENT) {
            diag_error_c_at("AS156", a->file, merged[i].line, merged[i].col,
                            "%s requires a list of symbol names",
                            is_global ? "global" : "extern");
            ok = false;
            break;
        }
        const LangTok *nm = &merged[i++];
        TypeDecl       attr;
        bool           typed = false;
        if (i < m && is_punct(&merged[i], ":")) {
            i++;
            if (i < m && merged[i].kind == LANG_TOK_IDENT) {
                const LangTok *word = &merged[i++];
                ok = nasm_parse_sym_attr(a, word, nm->text, &attr);
                typed = ok;
            }
            /* 末尾空冒号按无类型（ADR-0086 D3 的同款判据） */
        }
        if (ok) {
            ok = decl_add(a, nm, is_global);
        }
        if (ok && typed) {
            ok = sym_attr_set(a, nm, &attr);
        }
    }
    if (merged_owned) {
        free((void *)merged); /* 文本借用池，只释放数组 */
    }
    return ok;
}

/* global/extern 语句：逗号分隔的符号名列表（.name 先归属当前归属基）。
 * 第一趟收集声明；第二趟为空操作（语法已在第一趟校验）。 */
static bool asm_global_extern(Asm *a, const LangIrStmt *s, size_t body,
                              bool is_global) {
    const char *dir = is_global ? "global" : "extern";

    if (!lang_fmt_is_obj(a->format)) {
        if (!a->nasm) {
            diag_error_c_at("AS155", a->file, s->line, s->col,
                            "'%s' requires an object format "
                            "(elf64, win64, macho64, elf32, win32 or macho32)",
                            dir);
            return false;
        }
        /* ADR-0086 D1–D4：NASM 的 bin 后端接受无类型 global/extern，只是把
         * 名字记进 map 文件标签表，不产任何字节。带类型的写法在 NASM 里
         * 要到符号定义处才报错；这里在声明处就拒收（不会静默错字节，见
         * ADR-0086 D3 的登记偏离）。末尾空冒号 `foo:` 不算类型。 */
        if (a->pass == 1) {
            for (size_t i = body; i < s->n; i++) {
                const LangTok *t = &s->v[i];
                if (is_punct(t, ":") && i + 1 < s->n) {
                    diag_error_c_at("AS253", a->file, t->line, t->col,
                                    "binary output format does not support "
                                    "special symbol types");
                    return false;
                }
                if (t->kind == LANG_TOK_IDENT && strncmp(t->text, "..", 2) == 0 &&
                    t->text[2] && t->text[2] != '@') {
                    diag_error_c_at("AS253", a->file, t->line, t->col,
                                    "unrecognised special symbol '%s'",
                                    t->text);
                    return false;
                }
            }
        }
        return true;
    }
    if (a->pass == 2) {
        return true;
    }
    if (a->nasm) {
        /* ADR-0089 D1：对象格式 + NASM 方言走独立的符号列表解析；默认
         * 方言仍用下面这段只认裸符号名的旧路径。 */
        return asm_global_extern_nasm_obj(a, s, body, is_global);
    }
    if (body >= s->n) {
        diag_error_c_at("AS156", a->file, s->line, s->col,
                        "%s requires a list of symbol names", dir);
        return false;
    }
    const LangTok *merged = NULL;
    size_t         m = 0;
    bool           merged_owned = false;
    if (!merge_local_refs(a, s->v + body, s->n - body, &merged, &m,
                          &merged_owned)) {
        return false;
    }
    Slice *slices = NULL;
    size_t count = 0;
    bool   ok = split_operands(a, merged, m, 0, s->line, s->col, &slices,
                               &count);
    for (size_t k = 0; ok && k < count; k++) {
        const LangTok *t = &merged[slices[k].start];
        if (slices[k].len != 1 || t->kind != LANG_TOK_IDENT) {
            diag_error_c_at("AS156", a->file, t->line, t->col,
                            "%s requires a list of symbol names", dir);
            ok = false;
            break;
        }
        if (!decl_add(a, t, is_global)) {
            ok = false;
            break;
        }
    }
    free(slices);
    if (merged_owned) {
        free((void *)merged); /* 文本借用池，只释放数组 */
    }
    return ok;
}

/* 符号类型的规范拼写（诊断用，ADR-0093 起含 gnu_ifunc/notype）。 */
static const char *sym_type_name(LangSymType t) {
    switch (t) {
    case LANG_SYM_FUNC:  return "function";
    case LANG_SYM_OBJECT: return "object";
    case LANG_SYM_IFUNC: return "gnu_ifunc";
    default:             return "notype";
    }
}

static TypeDecl *type_decl_find(TypeDecl *arr, size_t n, const char *name) {
    for (size_t i = 0; i < n; i++) {
        if (strcmp(arr[i].name, name) == 0) {
            return &arr[i];
        }
    }
    return NULL;
}

/* `type <name> <kind>` 语句（ADR-0046）。
 * 名字操作数走 merge_local_refs，所以 `.name` 形式可用；kind 词表只有
 * `function` 与 `object`（大小写不敏感）。重复声明同值幂等、异值报错。
 * 第一趟收集，第二趟空操作（符号存在性在第一趟末统一校验）。 */
static bool asm_symbol_type(Asm *a, const LangIrStmt *s, size_t body) {
    if (!lang_fmt_is_obj(a->format)) {
        diag_error_c_at("AS157", a->file, s->line, s->col,
                        "'type' requires an object format "
                        "(elf64, win64, macho64, elf32, win32 or macho32)");
        return false;
    }
    if (a->pass == 2) {
        return true;
    }
    if (body >= s->n) {
        diag_error_c_at("AS158", a->file, s->line, s->col,
                        "type requires a symbol name and a type");
        return false;
    }
    const LangTok *merged = NULL;
    size_t         m = 0;
    bool           merged_owned = false;
    if (!merge_local_refs(a, s->v + body, s->n - body, &merged, &m,
                          &merged_owned)) {
        return false;
    }
    /* 不用 split_operands：它按逗号切，而 `type add function` 是
     * 「名字 类型」两个以空白分隔的记号，中间没有逗号。这里直接要求
     * 恰好两个标识符记号。 */
    LangSymType kind = LANG_SYM_NOTYPE;
    bool        ok = true;
    if (m != 2 || merged[0].kind != LANG_TOK_IDENT ||
        merged[1].kind != LANG_TOK_IDENT) {
        const LangTok *at = m > 0 ? &merged[m - 1] : &s->v[s->n - 1];
        diag_error_c_at("AS158", a->file, at->line, at->col,
                        "type requires a symbol name and a type");
        ok = false;
    } else if (strcasecmp(merged[1].text, "function") == 0) {
        kind = LANG_SYM_FUNC;
    } else if (strcasecmp(merged[1].text, "object") == 0) {
        kind = LANG_SYM_OBJECT;
    } else {
        diag_error_c_at("AS159", a->file, merged[1].line, merged[1].col,
                        "unknown symbol type '%s'; expected 'function' "
                        "or 'object'",
                        merged[1].text);
        ok = false;
    }
    if (ok) {
        TypeDecl attr;
        attr.kind = SYM_ATTR_TYPE;
        attr.type = kind;
        attr.bind = LANG_BIND_GLOBAL;
        attr.vis = LANG_VIS_DEFAULT;
        ok = sym_attr_set(a, &merged[0], &attr);
    }
    if (merged_owned) {
        free((void *)merged); /* 文本借用池，只释放数组 */
    }
    return ok;
}

/* 第一趟末校验 global/extern 与定义的一致性（设计 3.1 规则 1-3）。 */
static bool asm_validate_decls(Asm *a) {
    bool ok = true;

    for (size_t i = 0; i < a->n_globals; i++) {
        const char *name = a->global_decls[i].name;
        if (decl_find(a->extern_decls, a->n_externs, name)) {
            diag_error_c_at("AS161", a->file, a->global_decls[i].line,
                            a->global_decls[i].col,
                            "symbol '%s' is declared both global and extern",
                            name);
            ok = false;
            continue;
        }
        if (!lang_symtab_find(&a->syms, name)) {
            diag_error_c_at("AS162", a->file, a->global_decls[i].line,
                            a->global_decls[i].col,
                            "global symbol '%s' is not defined", name);
            ok = false;
        }
    }
    for (size_t i = 0; i < a->n_externs; i++) {
        const char *name = a->extern_decls[i].name;
        if (lang_symtab_find(&a->syms, name)) {
            diag_error_c_at("AS163", a->file, a->extern_decls[i].line,
                            a->extern_decls[i].col,
                            "extern symbol '%s' is also defined in this file",
                            name);
            ok = false;
        }
    }
    /* `type` 的目标必须「有定义」或「已 extern 声明」二者之一（ADR-0046
     * D3）：否则它既不会进符号表、也不会进重定位，类型无处落地。 */
    for (size_t i = 0; i < a->n_types; i++) {
        const char *name = a->type_decls[i].name;
        if (!lang_symtab_find(&a->syms, name) &&
            !decl_find(a->extern_decls, a->n_externs, name)) {
            diag_error_c_at("AS164", a->file, a->type_decls[i].line,
                            a->type_decls[i].col,
                            "type symbol '%s' is not defined", name);
            ok = false;
        }
    }
    return ok;
}

static bool asm_body(Asm *a, const LangIrStmt *s, size_t body);
/* 段内当前位置（定义在 asm_stmt 之后）：struc 的 at/iend 要按位置补零。 */
static uint64_t stmt_pos(const Asm *a, int sec);

/* 递归找表达式里第一个「布局期查不到」的符号名（ADR-0073 D3）。
 *
 * `times` 的计数必须在放置这条语句时就确定，所以只能依赖 `$`、`$$` 与
 * 本语句之前已定义并已定址的标签。前向引用与未定义在符号表里都查不到，
 * 这里先扫出来报 `AS242` 并点名——让它们落到 `asm_eval` 的 `AS012`
 * 「undefined symbol」会丢掉「布局期」这层约束，读者无从知道该把定义
 * 前移还是改成常量。 */
static const char *first_unresolved(const Asm *a, const LangExpr *e) {
    switch (e->kind) {
    case LANG_EXPR_IDENT: {
        /* NASM 的 `equ` 常量存在独立表里，但同样是布局期可求值的纯数值
         * （ADR-0085 D3；`times` 也受益）。 */
        int64_t dummy = 0;
        return lang_symtab_find(&a->syms, e->u.text) ||
                       asm_equ_find(a, e->u.text, &dummy)
                   ? NULL
                   : e->u.text;
    }
    case LANG_EXPR_UNARY:
        return first_unresolved(a, e->u.unary.operand);
    case LANG_EXPR_WRT:
        return first_unresolved(a, e->u.wrt.expr);
    case LANG_EXPR_BINARY: {
        const char *r = first_unresolved(a, e->u.binary.lhs);
        return r ? r : first_unresolved(a, e->u.binary.rhs);
    }
    case LANG_EXPR_CALL:
        for (size_t i = 0; i < e->u.call.n_args; i++) {
            const char *r = first_unresolved(a, e->u.call.args[i]);
            if (r) {
                return r;
            }
        }
        return NULL;
    default:
        return NULL;
    }
}

/* body 不许是位置类伪指令或嵌套 times（ADR-0073 D5）：重复它们要么让
 * 节被切 N 次、要么让 `org` 被执行 N 次，语义都不成立。 */
static bool times_body_forbidden(const char *t) {
    return strcasecmp(t, "org") == 0 || strcasecmp(t, "section") == 0 ||
           strcasecmp(t, "align") == 0 || strcasecmp(t, "bits") == 0 ||
           strcasecmp(t, "cpu") == 0 || strcasecmp(t, "global") == 0 ||
           strcasecmp(t, "extern") == 0 || strcasecmp(t, "type") == 0 ||
           strcasecmp(t, "times") == 0;
}

/* `times <count> <statement>`（ADR-0073 D1 / D3 / D4 / D5）。
 *
 * 计数在布局期求值（允许 `$`、`$$` 与已定址标签），然后对同一条 body
 * 反复分派——第一趟只累加长度、第二趟写出字节，由 asm_body 内部按
 * `a->pass` 自行区分，这里不需要重复判断。清单仍按**一条语句**记
 * （调用方 asm_stmt 只在外层记一次），故 times 归布局类、不自增
 * insns/data，`stmts − insns − data` 的口径保持自洽。 */
static bool asm_times(Asm *a, const LangIrStmt *s, size_t body) {
    LangExpr *ce = NULL;
    size_t    used = 0;
    if (!lang_parse_expr_prefix(a->file, s->v + body + 1, s->n - body - 1, &ce,
                                &used)) {
        return false;
    }
    size_t b = body + 1 + used;
    if (b >= s->n) {
        diag_error_c_at("AS242", a->file, s->line, s->col,
                        "times requires a statement after the repeat count");
        lang_expr_free(ce);
        return false;
    }
    const LangTok *bh = &s->v[b];
    if (bh->kind != LANG_TOK_IDENT) {
        diag_error_c_at("AS242", a->file, bh->line, bh->col,
                        "times body must be a data directive or an "
                        "instruction, got '%s'",
                        bh->text);
        lang_expr_free(ce);
        return false;
    }
    if (times_body_forbidden(bh->text)) {
        diag_error_c_at("AS242", a->file, bh->line, bh->col,
                        "times cannot repeat '%s' (positional directive or "
                        "nested times)",
                        bh->text);
        lang_expr_free(ce);
        return false;
    }
    /* body 不得带标签：`times 2 lbl: nop` 会重复定义 lbl。 */
    if (b + 1 < s->n && s->v[b + 1].kind == LANG_TOK_PUNCT &&
        strcmp(s->v[b + 1].text, ":") == 0) {
        diag_error_c_at("AS242", a->file, bh->line, bh->col,
                        "times body must not carry a label");
        lang_expr_free(ce);
        return false;
    }
    const char *bad = first_unresolved(a, ce);
    if (bad) {
        diag_error_c_at("AS242", a->file, ce->line, ce->col,
                        "repeat count of times must be computable at layout "
                        "time; '%s' is not defined yet",
                        bad);
        lang_expr_free(ce);
        return false;
    }
    int64_t n = 0;
    bool    ok = asm_eval(a, ce, &n, REF_ACC_ADDR);
    lang_expr_free(ce);
    if (!ok) {
        return false;
    }
    if (n < 0) {
        diag_error_c_at("AS243", a->file, s->line, s->col,
                        "repeat count of times cannot be negative (%lld)",
                        (long long)n);
        return false;
    }
    a->seen_stmt = true;
    if (n == 0) {
        return true;
    }
    if (n > (int64_t)a->max_rep) {
        diag_error_c_at("AS243", a->file, s->line, s->col,
                        "repeat count %lld exceeds limit %d", (long long)n,
                        a->max_rep);
        return false;
    }
    for (int64_t k = 0; k < n; k++) {
        if (!asm_body(a, s, b)) {
            return false;
        }
    }
    return true;
}

/* 从 body 索引开始分派一条语句的「主体」（标签已由 asm_stmt_inner 剥掉）。
 * 抽成独立函数是为了 `times` 能对同一段 body 反复调用（ADR-0073 D1）。 */
/* NASM 方言的 `equ`（ADR-0074 D3）：`name equ expr`。值必须在布局期可
 * 求值——这是 NASM 的 critical expression 口径，前向引用报 AS012
 * （undefined symbol），不推迟到下一趟。 */
static bool asm_equ(Asm *a, const LangIrStmt *s, size_t body) {
    const char *name = s->v[body].text;
    size_t      start = body + 2;

    LangExpr *e = NULL;
    if (!asm_parse_expr(a, s->v + start, s->n - start, &e)) {
        return false;
    }
    int64_t v = 0;
    bool    ok = asm_eval(a, e, &v, REF_ACC_ADDR);
    lang_expr_free(e);
    if (!ok) {
        return false;
    }
    asm_equ_set(a, name, v);
    a->seen_stmt = true;
    return true;
}

/* ---------------- NASM 的 struc 一族（ADR-0074 D8 / TC-109） ----------------
 *
 * NASM 把它当 macros/standard.mac 里的标准宏（`nasm -e` 实测展开）：
 *   struc NAME         →  `[absolute 0]` + `NAME:`
 *   `.member res*`     →  推进绝对偏移
 *   endstruc           →  `NAME_size equ ($-NAME)` + 恢复进入时**具名**的节
 *   istruc / at / iend →  按成员绝对偏移补零后写数据
 *
 * tatum 没有绝对段，改用已有的 equ 常量表（ADR-0074 D3）：成员值是纯数值，
 * 求值器不用改，`[esi + NAME.member]` 与 `dd NAME.member` 照旧。
 * **已知偏离**：这些名字不进符号表（`-l` 的符号区与 ELF `.symtab` 里没有），
 * 与 NASM 的绝对值符号不同；节字节不受影响。
 *
 * **`struc` 只收一个名字**（NASM 3.02 的宏是 `%imacro struc 1`，`%1` 贪婪吞掉
 * 其余记号：`struc point 4` 展开成标签 `point 4:`，随后 `point_size` 未定义）。
 * 不支持嵌套：NASM 的 `endstruc` 恢复的是**进入时具名的节**，内层 `endstruc`
 * 会把当前空间从绝对段拽回该节，于是外层 `NAME_size = $-NAME` 变成「节偏移
 * 减 0」，内层之后写的 `.member` 也落进真实节、且归属仍是内层名字（宏上下文
 * 没有 `%pop`）。实测 `struc outer / .x resd 1 / struc inner / .y resd 1 /
 * endstruc / endstruc` 给出 `outer_size = 0`（.text 空）或 `= 1`（.data 已有
 * 1 字节），是宏实现的副产物而非可用语义。这里直接拒绝（AS246），并在
 * `tests/compare_nasm/nasm_syntax_matrix.py` 里登记为 gap。
 */

/* `NAME_size`（NASM 的 `%{$strucname}_size`）。 */
static const char *struc_size_name(Asm *a, const char *name) {
    size_t len = strlen(name) + 5; /* "_size" */
    char  *buf = (char *)xmalloc(len + 1);
    snprintf(buf, len + 1, "%s_size", name);
    const char *out = lang_pool_intern(a->pool, buf, len);
    free(buf);
    return out;
}

/* 在段里补 count 个零字节（布局期只加长度，第二趟才真写）。 */
static void emit_zero_fill(Asm *a, int sec, uint64_t count) {
    if (count == 0) {
        return;
    }
    if (a->pass == 1) {
        a->secs[sec].size += count;
    } else if (a->secs[sec].type != LANG_SEC_NOBITS) {
        sbuf_fill(&a->secs[sec].bytes, 0, count);
    }
}

/* `struc NAME`：进入绝对偏移上下文。 */
static bool asm_struc(Asm *a, const LangIrStmt *s, size_t body) {
    if (a->struc_depth > 0) {
        diag_error_c_at("AS246", a->file, s->line, s->col,
                        "'%s' is inside a struc definition; nested struc is "
                        "not supported (NASM's endstruc restores the enclosing "
                        "section)",
                        s->v[body].text);
        return false;
    }
    if (body + 1 >= s->n || s->v[body + 1].kind != LANG_TOK_IDENT) {
        diag_error_c_at("AS244", a->file, s->line, s->col,
                        "struc requires a structure name");
        return false;
    }
    /* NASM 3.02 的宏是 `struc 1-2.nolist 0`：第二参数可选，但必须带逗号
     * （`struc pt, -40` 有效、`struc pt -40` 无效；TC-109 卡「只收一个
     * 参数」的结论已由 ADR-0080 D6 勘误）。 */
    int64_t     base = 0;
    /* 名字记号已在驻留池里，直接借用。 */
    const char *name = s->v[body + 1].text;
    if (body + 2 < s->n) {
        if (!is_punct(&s->v[body + 2], ",") || body + 3 >= s->n) {
            diag_error_c_at("AS244", a->file, s->line, s->col,
                            "struc takes an optional ', <base>' after its name");
            return false;
        }
        LangExpr *e = NULL;
        if (!asm_parse_expr(a, s->v + body + 3,
                                    s->n - body - 3, &e)) {
            return false;
        }
        if (expr_has_symbol(a, e)) {
            diag_error_c_at("AS244", a->file, s->line, s->col,
                            "struc base must be a constant expression");
            lang_expr_free(e);
            return false;
        }
        bool ok = asm_eval(a, e, &base, REF_ACC_ADDR);
        lang_expr_free(e);
        if (!ok) {
            return false;
        }
    }
    a->struc[a->struc_depth].name = name;
    a->struc[a->struc_depth].base = base;
    a->struc[a->struc_depth].off = base;
    a->struc[a->struc_depth].sec = a->cur;
    a->struc_depth++;
    asm_equ_set(a, name, base);
    /* NASM 的宏在 `[absolute N]` 之后发一条 `NAME:`，它就是后续 `.member`
     * 的归属基。 */
    set_last_label(a, name);
    a->seen_stmt = true;
    return true;
}

/* `endstruc`：定义 `NAME_size`，回到进入 struc 前的段。 */
static bool asm_endstruc(Asm *a, const LangIrStmt *s) {
    if (a->struc_depth <= 0) {
        diag_error_c_at("AS244", a->file, s->line, s->col,
                        "endstruc without matching struc");
        return false;
    }
    int     k = a->struc_depth - 1;
    int64_t size = a->struc[k].off - a->struc[k].base;
    asm_equ_set(a, struc_size_name(a, a->struc[k].name), size);
    a->cur = a->struc[k].sec;
    a->struc_depth--;
    a->seen_stmt = true;
    return true;
}

/* `istruc NAME`：记下结构名与实例化起点，其后由 `at`/`iend` 补零。 */
static bool asm_istruc(Asm *a, const LangIrStmt *s, size_t body) {
    if (a->in_istruc) {
        diag_error_c_at("AS245", a->file, s->line, s->col,
                        "istruc inside another istruc");
        return false;
    }
    if (body + 1 >= s->n || s->v[body + 1].kind != LANG_TOK_IDENT) {
        diag_error_c_at("AS244", a->file, s->line, s->col,
                        "istruc requires a structure name");
        return false;
    }
    const char *name = s->v[body + 1].text;
    int64_t     base = 0;
    int64_t     size = 0;
    if (!asm_equ_find(a, name, &base)) {
        diag_error_c_at("AS245", a->file, s->line, s->col,
                        "unknown structure '%s'", name);
        return false;
    }
    if (!asm_equ_find(a, struc_size_name(a, name), &size)) {
        diag_error_c_at("AS245", a->file, s->line, s->col,
                        "'%s' is not a complete structure (missing its "
                        "endstruc)",
                        name);
        return false;
    }
    int sec = sec_current(a);
    a->in_istruc = true;
    a->istruc_name = name;
    a->istruc_base = base;
    a->istruc_size = size;
    a->istruc_start = stmt_pos(a, sec);
    a->seen_stmt = true;
    return true;
}

/* `at <成员>[, <语句>]`：补零到成员偏移，再把右侧语句交给 asm_body。
 *
 * 成员名以 `.` 开头时拼成 `结构.成员`（NASM 的 at 宏对 `.` 开头单独处理），
 * 否则按独立名字查。 */
static bool asm_at(Asm *a, const LangIrStmt *s, size_t body) {
    if (!a->in_istruc) {
        diag_error_c_at("AS245", a->file, s->line, s->col,
                        "at outside istruc");
        return false;
    }
    if (body + 1 >= s->n) {
        diag_error_c_at("AS245", a->file, s->line, s->col,
                        "at requires a member name");
        return false;
    }
    /* 第一个顶层逗号切开：左边成员名，右边要写的语句。 */
    size_t comma = s->n;
    int    depth = 0;
    for (size_t k = body + 1; k < s->n; k++) {
        if (is_punct(&s->v[k], "[") || is_punct(&s->v[k], "(")) {
            depth++;
        } else if (is_punct(&s->v[k], "]") || is_punct(&s->v[k], ")")) {
            depth--;
        } else if (depth == 0 && is_punct(&s->v[k], ",")) {
            comma = k;
            break;
        }
    }
    const char *mname = NULL;
    if (is_punct(&s->v[body + 1], ".") && body + 2 < s->n &&
        s->v[body + 2].kind == LANG_TOK_IDENT) {
        mname = dotted_name(a, a->istruc_name, s->v[body + 2].text);
    } else {
        mname = s->v[body + 1].text;
    }
    int64_t target = 0;
    if (!asm_equ_find(a, mname, &target)) {
        diag_error_c_at("AS245", a->file, s->line, s->col,
                        "'%s' is not a member of '%s'", mname,
                        a->istruc_name);
        return false;
    }
    int      sec = sec_current(a);
    int64_t  here = (int64_t)stmt_pos(a, sec);
    int64_t  pad = (target - a->istruc_base) -
                   (here - (int64_t)a->istruc_start);
    if (pad < 0) {
        diag_error_c_at("AS245", a->file, s->line, s->col,
                        "at member '%s' overlaps data already written", mname);
        return false;
    }
    emit_zero_fill(a, sec, (uint64_t)pad);
    a->seen_stmt = true;
    if (comma < s->n) {
        return asm_body(a, s, comma + 1);
    }
    return true;
}

/* `iend`：补零到结构总长度。 */
static bool asm_iend(Asm *a, const LangIrStmt *s) {
    if (!a->in_istruc) {
        diag_error_c_at("AS245", a->file, s->line, s->col,
                        "iend without matching istruc");
        return false;
    }
    int     sec = sec_current(a);
    int64_t here = (int64_t)stmt_pos(a, sec);
    int64_t pad = a->istruc_size - (here - (int64_t)a->istruc_start);
    if (pad < 0) {
        diag_error_c_at("AS245", a->file, s->line, s->col,
                        "istruc of '%s' wrote past the end of the structure",
                        a->istruc_name);
        return false;
    }
    emit_zero_fill(a, sec, (uint64_t)pad);
    a->in_istruc = false;
    a->seen_stmt = true;
    return true;
}

/* ================================================================
 * ASM86/MASM 子集（ADR-0162）
 *
 * PCBIOS.ASM 的构造只有：`name SEGMENT AT n` / `ENDS`、`PROC/ENDP`、
 * `LABEL type`、`EQU`、`ORG`、`ASSUME`、`DB/DW/DD`（含 `?` 与
 * `n DUP(?)`）、冒号标签与普通指令。这里只实现这些，其余语句落回
 * 既有指令路径；白名单外的构造在 `asm86_stmt` 里显式报 AS260，不做
 * 静默兼容。
 * ================================================================ */

/* 定义 ASM86 标签并记录宽度（只在第一趟写符号表）。 */
static bool asm86_def_label(Asm *a, const char *name, int line, int col,
                            int width) {
    if (a->pass != 1) {
        return true;
    }
    if (!define_label(a, name, line, col)) {
        return false;
    }
    if (width > 0) {
        asm86_width_set(a, name, width);
    }
    return true;
}

/* 一段 ASM86 数据：`?`、`n DUP(?)`、字符串与整数表达式。
 * `?` 只占长度、不写真实字节，也不算初始化（ROM 映像不复制它）。 */
static bool asm86_data(Asm *a, const LangIrStmt *s, size_t body, int width,
                       const char *dir) {
    if (body >= s->n) {
        diag_error_c_at("AS127", a->file, s->line, s->col,
                        "%s requires at least one operand", dir);
        return false;
    }
    Slice *slices = NULL;
    size_t count = 0;
    if (!split_operands(a, s->v, s->n, body, s->line, s->col, &slices,
                        &count)) {
        return false;
    }
    int      sec = sec_current(a);
    Section *sc = &a->secs[sec];
    bool     ok = true;

    for (size_t k = 0; ok && k < count; k++) {
        size_t         start = slices[k].start;
        size_t         len = slices[k].len;
        const LangTok *first = &s->v[start];

        /* `?`：保留 width 字节，不初始化。 */
        if (len == 1 && is_punct(first, "?")) {
            if (a->pass == 1) {
                sc->size += (uint64_t)width;
            } else {
                sbuf_fill(&sc->bytes, 0x00, (uint64_t)width);
            }
            continue;
        }
        /* `n DUP(?)`：计数是布局期常量。 */
        if (len == 5 && s->v[start + 1].kind == LANG_TOK_IDENT &&
            strcasecmp(s->v[start + 1].text, "dup") == 0 &&
            is_punct(&s->v[start + 2], "(") &&
            is_punct(&s->v[start + 3], "?") &&
            is_punct(&s->v[start + 4], ")")) {
            LangExpr *ce = NULL;
            if (!asm_parse_expr(a, s->v + start, 1, &ce)) {
                ok = false;
                break;
            }
            int64_t n = 0;
            bool    eok = asm_eval(a, ce, &n, REF_ACC_ADDR);
            lang_expr_free(ce);
            if (!eok) {
                ok = false;
                break;
            }
            if (n < 0) {
                diag_error_c_at("AS263", a->file, first->line, first->col,
                                "DUP count cannot be negative");
                ok = false;
                break;
            }
            uint64_t total = (uint64_t)n * (uint64_t)width;
            if (a->pass == 1) {
                sc->size += total;
            } else {
                sbuf_fill(&sc->bytes, 0x00, total);
            }
            continue;
        }
        /* 字符串：按原字节写出（宽度 > 1 时整元素补零，与 db/dw 一致）。 */
        if (len == 1 && first->kind == LANG_TOK_STRING) {
            unsigned char *str = NULL;
            size_t         nb = 0;
            char           quote = 0;
            if (!decode_quoted(a, first, &str, &nb, &quote)) {
                ok = false;
                break;
            }
            size_t pad = 0;
            if (nb > 0 && width > 1) {
                pad = ((nb + (size_t)width - 1) / (size_t)width) *
                          (size_t)width -
                      nb;
            }
            if (a->pass == 1) {
                sc->size += (uint64_t)(nb + pad);
            } else if (nb > 0) {
                asm86_mark_init(sc, sc->bytes.len);
                sbuf_putn(&sc->bytes, (const char *)str, nb);
                if (pad) {
                    sbuf_fill(&sc->bytes, 0, (uint64_t)pad);
                }
            }
            free(str);
            continue;
        }
        if (a->pass == 1) {
            sc->size += (uint64_t)width;
            continue;
        }
        LangExpr *e = NULL;
        if (!asm_parse_expr(a, s->v + start, len, &e)) {
            ok = false;
            break;
        }
        int64_t v = 0;
        bool    eok = asm_eval(a, e, &v, REF_ACC_ADDR);
        lang_expr_free(e);
        if (!eok) {
            ok = false;
            break;
        }
        asm86_mark_init(sc, sc->bytes.len);
        ok = emit_value(a, v, width, dir, first->line, first->col, false);
    }
    free(slices);
    return ok;
}
/* 一条 ASM86 语句。*handled 为 false 表示不是本子集能认的语句（普通
 * 指令），交回 asm_body。 */
static bool asm_body(Asm *a, const LangIrStmt *s, size_t body);

static bool asm86_stmt(Asm *a, const LangIrStmt *s, bool *handled) {
    bool   ok = true;
    size_t body;

    *handled = true;
    body = asm_labels(a, s, &ok);
    if (!ok) {
        return false;
    }
    if (body == s->n) {
        a->seen_stmt = true;
        return true;
    }
    const LangTok *h = &s->v[body];

    if (h->kind != LANG_TOK_IDENT) {
        *handled = true;
        return asm_body(a, s, body);
    }

    /* `name <伪指令>`：EQU/LABEL/PROC/ENDP/SEGMENT/ENDS/DB/DW/DD。 */
    if (body + 1 < s->n && s->v[body + 1].kind == LANG_TOK_IDENT) {
        const char *dir = s->v[body + 1].text;

        if (strcasecmp(dir, "equ") == 0) {
            a->seen_stmt = true;
            return asm_equ(a, s, body);
        }
        if (strcasecmp(dir, "label") == 0) {
            int width = 0;
            int far = -1; /* -1 未声明、0 NEAR、1 FAR */
            if (body + 2 < s->n && s->v[body + 2].kind == LANG_TOK_IDENT) {
                const char *ty = s->v[body + 2].text;
                if (strcasecmp(ty, "byte") == 0) {
                    width = 1;
                } else if (strcasecmp(ty, "word") == 0) {
                    width = 2;
                } else if (strcasecmp(ty, "dword") == 0) {
                    width = 4;
                } else if (strcasecmp(ty, "far") == 0) {
                    far = 1;
                } else if (strcasecmp(ty, "near") == 0) {
                    far = 0;
                } else {
                    diag_error_c_at("AS260", a->file, s->v[body + 2].line,
                                    s->v[body + 2].col,
                                    "unsupported LABEL type '%s'", ty);
                    return false;
                }
            }
            a->seen_stmt = true;
            if (a->pass == 1 && far >= 0) {
                asm86_far_set(a, h->text, far);
            }
            return asm86_def_label(a, h->text, h->line, h->col, width);
        }
        if (strcasecmp(dir, "proc") == 0) {
            int far = 0;
            if (body + 2 < s->n && s->v[body + 2].kind == LANG_TOK_IDENT) {
                const char *ty = s->v[body + 2].text;
                if (strcasecmp(ty, "far") == 0) {
                    far = 1;
                } else if (strcasecmp(ty, "near") != 0) {
                    diag_error_c_at("AS260", a->file, s->v[body + 2].line,
                                    s->v[body + 2].col,
                                    "unsupported PROC distance '%s'", ty);
                    return false;
                }
            }
            /* ASM86 相位布局：PROC 打开新序号，过程入口标签与过程体内
             * 的标签同属一段（ADR-0162 D3）。 */
            a->proc_epoch++;
            if (!asm86_def_label(a, h->text, h->line, h->col, 0)) {
                return false;
            }
            if (a->proc_depth < (int)(sizeof a->proc / sizeof a->proc[0])) {
                a->proc[a->proc_depth].name =
                    lang_pool_intern(a->pool, h->text, strlen(h->text));
                a->proc[a->proc_depth].far = far;
                a->proc_depth++;
            }
            a->seen_stmt = true;
            return true;
        }
        if (strcasecmp(dir, "endp") == 0) {
            if (a->proc_depth > 0) {
                a->proc_depth--;
            }
            a->proc_epoch++;
            a->seen_stmt = true;
            return true;
        }
        if (strcasecmp(dir, "segment") == 0) {
            if (body + 3 >= s->n ||
                s->v[body + 2].kind != LANG_TOK_IDENT ||
                strcasecmp(s->v[body + 2].text, "at") != 0) {
                diag_error_c_at("AS261", a->file, s->line, s->col,
                                "ASM86 SEGMENT requires 'AT <paragraph>'");
                return false;
            }
            LangExpr *e = NULL;
            if (!asm_parse_expr(a, s->v + body + 3, s->n - body - 3, &e)) {
                return false;
            }
            if (expr_has_symbol(a, e)) {
                diag_error_c_at("AS261", a->file, s->line, s->col,
                                "SEGMENT AT requires a constant paragraph");
                lang_expr_free(e);
                return false;
            }
            int64_t seg = 0;
            bool    eok = asm_eval(a, e, &seg, REF_ACC_ADDR);
            lang_expr_free(e);
            if (!eok) {
                return false;
            }
            int idx = sec_ensure(a, h->text);
            a->secs[idx].absolute = true;
            a->secs[idx].abs_base = (uint64_t)seg * 16u;
            a->cur = idx;
            asm_equ_set(a, h->text, seg);
            a->seen_stmt = true;
            return true;
        }
        if (strcasecmp(dir, "ends") == 0) {
            a->cur = -1;
            a->seen_stmt = true;
            return true;
        }
        if (is_data_directive(dir)) {
            char canon[3];
            canon[0] = 'd';
            canon[1] = (char)(dir[1] | 0x20);
            canon[2] = '\0';
            int width = data_width(dir);
            if (!asm86_def_label(a, h->text, h->line, h->col, width)) {
                return false;
            }
            a->cur_kind = LST_KIND_DATA;
            a->seen_stmt = true;
            return asm86_data(a, s, body + 2, width, canon);
        }
    }

    if (strcasecmp(h->text, "assume") == 0 ||
        strcasecmp(h->text, "end") == 0) {
        a->seen_stmt = true;
        return true;
    }
    if (strcasecmp(h->text, "org") == 0) {
        if (body + 1 >= s->n) {
            diag_error_c_at("AS143", a->file, s->line, s->col,
                            "org requires an expression");
            return false;
        }
        LangExpr *e = NULL;
        if (!asm_parse_expr(a, s->v + body + 1, s->n - body - 1, &e)) {
            return false;
        }
        if (expr_has_symbol(a, e)) {
            diag_error_c_at("AS144", a->file, s->line, s->col,
                            "org requires a constant expression");
            lang_expr_free(e);
            return false;
        }
        int64_t v = 0;
        bool    eok = asm_eval(a, e, &v, REF_ACC_ADDR);
        lang_expr_free(e);
        if (!eok) {
            return false;
        }
        int sec = sec_current(a);
        if (a->pass == 1) {
            a->secs[sec].size = (uint64_t)v;
        } else if ((uint64_t)v > a->secs[sec].bytes.len) {
            /* 原 ASM86 用 0xFF（ROM 填充字节）补 `ORG` 前跳留下的空隙；
             * 默认方言仍补 0x00（ADR-0162 D3，TC-222 后续）。 */
            unsigned char pad = a->compat_asm86
                                    ? (unsigned char)(a->bin_gap_fill & 0xFF)
                                    : 0x00;
            sbuf_fill(&a->secs[sec].bytes, pad,
                      (uint64_t)v - a->secs[sec].bytes.len);
        }
        a->seen_stmt = true;
        return true;
    }
    if (is_data_directive(h->text)) {
        char canon[3];
        canon[0] = 'd';
        canon[1] = (char)(h->text[1] | 0x20);
        canon[2] = '\0';
        a->cur_kind = LST_KIND_DATA;
        a->seen_stmt = true;
        return asm86_data(a, s, body + 1, data_width(h->text), canon);
    }

    /* 不是伪指令：普通指令。asm_labels 已经在本函数开头消费过标签，
     * 这里直接进 asm_body，避免第二次定义同名标签。 */
    *handled = true;
    return asm_body(a, s, body);
}

static bool asm_body(Asm *a, const LangIrStmt *s, size_t body) {
    const LangTok *head;
    const LangTok *vex_tok = NULL;    /* 首个选择前缀记号（三类共用） */
    const char    *sel_name = "{vex}"; /* 诊断里点名用 */
    bool           sel_vex = false;    /* 真 = 出现过 `{vex}`（只它能置
                                        * force_vex；`{evex}`/`{nf}` 走
                                        * a->enc_evex，两者互斥） */

    /* 语句级编码选择前缀（ADR-0143 的 `{vex}`、ADR-0174 的 `{evex}`/`{nf}`）。
     * 重复写与大小写均按 NASM 接受，故循环剥除；只记首个位置用于诊断。 */
    a->enc_evex = 0;
    a->enc_nf = 0;
    a->enc_rex2 = 0;
    a->enc_scc = -1;
    a->enc_dfv = 0;
    a->enc_dfv_set = 0;
    a->enc_mn = NULL;
    /* `{vex}` 仍是 NASM 方言专有（ADR-0143）；`{evex}`/`{nf}` 两种方言都收
     * ——它们与 `{k}`/`{z}` 一样是 tatum 自己的装饰符语法，反汇编输出必须
     * 能被默认方言重编回去（ADR-0174 D6 的往返要求）。 */
    for (;;) {
        {
            unsigned sel = head_prefix_at(s->v, s->n, body);
            if (!sel || ((sel & 1u) && !a->nasm)) {
                break;
            }
            if (!vex_tok) {
                vex_tok = &s->v[body];
                sel_name = (sel & 8u) ? "{rex2}"
                           : (sel & 4u) ? "{nf}"
                           : (sel & 2u) ? "{evex}"
                                        : "{vex}";
            }
            if (sel & 1u) {
                sel_vex = true;
            }
            if (sel & 2u) {
                a->enc_evex = 1;
            }
            if (sel & 4u) {
                a->enc_nf = 1;
                a->enc_evex = 1;
            }
            if (sel & 8u) {
                a->enc_rex2 = 1;
            }
            body += 3;
        }
    }
    if (body >= s->n) {
        if (vex_tok) {
            diag_error_c_at("AS259", a->file, vex_tok->line, vex_tok->col,
                            "'%s' must directly precede an instruction",
                            sel_name);
            return false;
        }
        return true;
    }
    head = &s->v[body];
    if (head->kind != LANG_TOK_IDENT) {
        diag_error_c_at("AS165", a->file, head->line, head->col,
                        "expected label, directive or instruction, got '%s'",
                        head->text);
        return false;
    }
    /* 带 `{vex}` 的语句不走伪指令分派：NASM 只允许它修饰可编出
     * VEX 形式的指令，`{vex} db 1` / `{vex} rep movsb` 都必须报错。 */
    if (vex_tok) {
        goto do_insn;
    }
    /* `times` 是语句前缀（ADR-0073 D1），必须在其它伪指令分支之前拦下：
     * 它的 body 可以是任何一条可重复语句，由 asm_times 再分派一次。 */
    if (strcasecmp(head->text, "times") == 0) {
        return asm_times(a, s, body);
    }
    /* 独立 o16/o32 前缀行（ADR-0168 D3）：NASM 允许前缀单独成句，只发
     * 前缀字节。判据与指令体的 want_size_prefix 同源——请求宽度不等于模式
     * 默认宽度才发 0x66；这是逐行行为，不把宽度状态带到下一句。 */
    if (body + 1 >= s->n &&
        (strcasecmp(head->text, "o16") == 0 ||
         strcasecmp(head->text, "o32") == 0)) {
        int want = (strcasecmp(head->text, "o16") == 0) ? 2 : 4;
        int sec = sec_current(a);
        if (!check_nobits_write(a, s->line, s->col)) {
            return false;
        }
        if (want_size_prefix(a, want)) {
            if (a->pass == 1) {
                a->secs[sec].size += 1;
            } else {
                sbuf_putc(&a->secs[sec].bytes, 0x66);
            }
        }
        a->cur_kind = LST_KIND_INSN;
        a->seen_stmt = true;
        return true;
    }
    /* NASM 方言的 `name equ expr`（无冒号，ADR-0074 D3）。 */
    if (a->nasm && body + 1 < s->n &&
        s->v[body + 1].kind == LANG_TOK_IDENT &&
        strcasecmp(s->v[body + 1].text, "equ") == 0) {
        return asm_equ(a, s, body);
    }
    /* struc 是绝对偏移上下文，没有位置可写（NASM 同样拒绝：绝对段不能
     * 发射数据）。`res*`、`equ`、标签与 struc 自己的伪指令不受影响。 */
    if (a->struc_depth > 0 &&
        (is_data_directive(head->text) ||
         strcasecmp(head->text, "float") == 0 ||
         strcasecmp(head->text, "double") == 0 ||
         strcasecmp(head->text, "incbin") == 0 ||
         strcasecmp(head->text, "align") == 0)) {
        diag_error_c_at("AS247", a->file, s->line, s->col,
                        "'%s' cannot emit bytes inside a struc definition",
                        head->text);
        return false;
    }
    if (strcasecmp(head->text, "global") == 0) {
        bool ok2 = asm_global_extern(a, s, body + 1, true);
        a->seen_stmt = true;
        return ok2;
    }
    if (strcasecmp(head->text, "extern") == 0) {
        bool ok2 = asm_global_extern(a, s, body + 1, false);
        a->seen_stmt = true;
        return ok2;
    }
    if (strcasecmp(head->text, "type") == 0) {
        bool ok2 = asm_symbol_type(a, s, body + 1);
        a->seen_stmt = true;
        return ok2;
    }
    /* 宽数据伪指令的空写法（ADR-0168 D1）：只接受无操作数，产 0 字节；
     * 带操作数需要 80/128/256/512 位初值格式，落回既有 AS121 拒绝路径。 */
    if (is_wide_data_directive(head->text) && body + 1 >= s->n) {
        return true;
    }
    if (is_data_directive(head->text)) {
        /* 错误信息使用小写规范名 */
        char canon[3];
        canon[0] = 'd';
        canon[1] = (char)(head->text[1] | 0x20);
        canon[2] = '\0';
        bool ok2 = asm_data(a, s, body + 1, canon, data_width(head->text));
        a->cur_kind = LST_KIND_DATA;
        a->seen_stmt = true;
        return ok2;
    }
    if (strcasecmp(head->text, "float") == 0) {
        bool ok2 = asm_float_data(a, s, body + 1, 4, "float");
        a->cur_kind = LST_KIND_DATA;
        a->seen_stmt = true;
        return ok2;
    }
    if (strcasecmp(head->text, "double") == 0) {
        bool ok2 = asm_float_data(a, s, body + 1, 8, "double");
        a->cur_kind = LST_KIND_DATA;
        a->seen_stmt = true;
        return ok2;
    }
    /* ADR-0085 D1：incbin 只在 NASM 方言开放；默认方言仍报 AS121。 */
    if (a->nasm && strcasecmp(head->text, "incbin") == 0) {
        bool ok2 = asm_incbin(a, s, body + 1);
        a->cur_kind = LST_KIND_DATA;
        a->seen_stmt = true;
        return ok2;
    }
    if (strcasecmp(head->text, "org") == 0) {
        bool ok2 = asm_org(a, s, body + 1);
        a->seen_stmt = true;
        return ok2;
    }
    if (strcasecmp(head->text, "section") == 0) {
        bool ok2 = asm_section(a, s, body + 1);
        a->seen_stmt = true;
        return ok2;
    }
    if (strcasecmp(head->text, "align") == 0) {
        bool ok2 = asm_align(a, s, body + 1);
        a->seen_stmt = true;
        return ok2;
    }
    if (a->nasm && strcasecmp(head->text, "alignb") == 0) {
        bool ok2 = asm_alignb(a, s, body + 1);
        a->seen_stmt = true;
        return ok2;
    }
    if (a->nasm && strcasecmp(head->text, "sectalign") == 0) {
        bool ok2 = asm_sectalign(a, s, body + 1);
        a->seen_stmt = true;
        return ok2;
    }
    if (a->nasm && strcasecmp(head->text, "default") == 0) {
        /* 位置类指令：带标签前缀时才参与 org 位置检查（同 bits）。 */
        if (body > 0) {
            a->seen_stmt = true;
        }
        return asm_default(a, s, body + 1);
    }
    /* NASM 的 struc 一族（ADR-0074 D8 / TC-109）：只在 nasm 方言下认，
     * 默认方言里 `struc foo` 仍按未知语句报错，不悄悄改语义。 */
    if (a->nasm && strcasecmp(head->text, "struc") == 0) {
        return asm_struc(a, s, body);
    }
    if (a->nasm && strcasecmp(head->text, "endstruc") == 0) {
        return asm_endstruc(a, s);
    }
    if (a->nasm && strcasecmp(head->text, "istruc") == 0) {
        return asm_istruc(a, s, body);
    }
    if (a->nasm && strcasecmp(head->text, "at") == 0) {
        return asm_at(a, s, body);
    }
    if (a->nasm && strcasecmp(head->text, "iend") == 0) {
        return asm_iend(a, s);
    }
    if (is_res_directive(head->text)) {
        char canon[5];
        snprintf(canon, sizeof canon, "res%c", (char)(head->text[3] | 0x20));
        bool ok2 = asm_res(a, s, body + 1, canon, res_width(head->text));
        a->seen_stmt = true;
        return ok2;
    }
    if (strcasecmp(head->text, "bits") == 0) {
        /* bits 不产生输出；带标签前缀时仍按普通语句参与 org 位置检查。 */
        if (body > 0) {
            a->seen_stmt = true;
        }
        return asm_bits(a, s, body + 1);
    }
    if (strcasecmp(head->text, "cpu") == 0) {
        /* cpu 不产生输出；带标签前缀时仍按普通语句参与 org 位置检查。 */
        if (body > 0) {
            a->seen_stmt = true;
        }
        return asm_cpu(a, s, body + 1);
    }

do_insn:
    if (vex_tok) {
        if (nasm_directive_or_prefix_word(head->text)) {
            diag_error_c_at("AS259", a->file, vex_tok->line, vex_tok->col,
                            "'%s' must directly precede an instruction",
                            sel_name);
            return false;
        }
    }
    if (a->struc_depth > 0) {
        diag_error_c_at("AS247", a->file, s->line, s->col,
                        "instructions cannot be used inside a struc "
                        "definition");
        return false;
    }
    int sec = sec_current(a);
    if (!check_nobits_write(a, s->line, s->col)) {
        return false;
    }
    a->cur_kind = LST_KIND_INSN;
    SBuf tmp;
    sbuf_init(&tmp);
    a->nop_after = 0;
    bool ok2 = encode_insn(a, s, body, &tmp, sel_vex,
                           vex_tok ? vex_tok->line : 0,
                           vex_tok ? vex_tok->col : 0);
    if (ok2) {
        bool extra_nop = false;
        if (a->pass == 1) {
            if (a->nop_after) {
                asm86_extra_nop_add(a, a->cur_index);
                extra_nop = true;
            }
        } else if (asm86_extra_nop_has(a, a->cur_index)) {
            extra_nop = true; /* 第一趟已登记：补 0x90，保持地址与两趟一致 */
        }
        if (extra_nop) {
            put8(&tmp, 0x90);
        }
        if (a->pass == 1) {
            a->secs[sec].size += (uint64_t)tmp.len;
        } else if (tmp.len > 0) {
            if (a->asm86) {
                asm86_mark_init(&a->secs[sec], a->secs[sec].bytes.len);
            }
            sbuf_putn(&a->secs[sec].bytes, tmp.data, tmp.len);
        }
    }
    sbuf_free(&tmp);
    a->seen_stmt = true;
    return ok2;
}

/* 一条语句的入口：剥掉标签前缀后交给 asm_body。
 *
 * 默认「布局类」：只有真正编码指令的那条路改成 INSN。写漏一个布局分支的
 * 后果是少算一条指令（总量对不上时能发现），反过来多算一条就查不出来了
 * （ADR-0060 D3 / TC-091）。 */
static bool asm_stmt_inner(Asm *a, const LangIrStmt *s) {
    bool ok = true;
    a->cur_kind = LST_KIND_OTHER;
    /* 只有指令发射期才有「形式的访问串」；数据伪指令、分支目标、计数
     * 表达式里的引用一律按 `A`（取地址/取值）记（ADR-0065 D4）。 */
    a->cur_ol = NULL;
    a->cur_acc = 0;
    if (a->asm86) {
        bool handled = false;
        bool aok = asm86_stmt(a, s, &handled);
        if (handled) {
            return aok;
        }
    }
    size_t body = asm_labels(a, s, &ok);
    if (!ok) {
        return false;
    }
    if (body == s->n) {
        a->seen_stmt = true; /* 纯标签语句 */
        return true;
    }
    return asm_body(a, s, body);
}

/* 段内当前位置：第一趟看累计长度，第二趟看已写出的字节数。
 * 两者对同一语句应一致（布局已在前一趟定好），nobits 段第二趟不写出
 * 字节，位置信息只由第一趟提供。 */
static uint64_t stmt_pos(const Asm *a, int sec) {
    if (sec < 0) {
        return 0;
    }
    return (a->pass == 1) ? a->secs[sec].size : a->secs[sec].bytes.len;
}

/* 记录一条语句的清单信息（want_list 为假时不做任何事）。 */
static bool asm_stmt(Asm *a, const LangIrStmt *s) {
    if (!a->want_list) {
        return asm_stmt_inner(a, s);
    }

    int      sec0 = a->cur;
    uint64_t pos0 = stmt_pos(a, sec0);
    bool     ok = asm_stmt_inner(a, s);
    if (!ok) {
        return false;
    }

    LstRec  *r = &a->list[a->cur_index];
    int      sec1 = a->cur;
    uint64_t pos1 = stmt_pos(a, sec1);
    /* 语句开始时还没有段（第一条产生输出的语句会建默认段）：从新段起点算，
     * 否则会把本语句自己写出的字节算成本语句的起始偏移。 */
    uint64_t off = (sec0 < 0) ? 0 : (sec1 == sec0 ? pos0 : pos1);
    if (a->pass == 1) {
        r->sec = sec1;
        r->off = off;
        r->size = pos1 - off;
        r->base = a->org_base;
    } else {
        r->b_off = off;
        r->b_len = (uint32_t)(pos1 - off);
    }
    r->kind = a->cur_kind;
    return true;
}

static bool asm_pass(Asm *a, const LangIr *ir) {
    for (size_t i = 0; i < ir->n; i++) {
        /* 第二趟跳过第一趟已报过错的语句：否则同一条错误会输出两次。 */
        if (a->pass == 2 && a->failed_stmt && a->failed_stmt[i]) {
            continue;
        }
        a->cur_index = i;
        if (!asm_stmt(a, &ir->v[i])) {
            if (a->failed_stmt) {
                a->failed_stmt[i] = true;
            }
            /* 恢复（ADR-0039 D5）：两趟都继续收错（第一趟收编码/操作数类、
             * 第二趟收值与未定义符号类）。失败语句不推进 sec.size——指令走
             * 临时 SBuf，失败即 0 字节。 */
            if (diag_over_limit()) {
                return false;
            }
            continue;
        }
    }
    return true;
}

/* 分配段输出偏移：bin 按首次出现顺序拼接；elf64 节偏移从 0 开始
 * （地址由链接器决定，符号值 = 节内偏移）。 */
static void assign_file_off(Asm *a) {
    uint64_t off = 0;
    for (size_t k = 0; k < a->n_secs; k++) {
        /* ASM86 绝对段各自独立编址：符号值与 `$` 都是段内偏移，
         * 因此文件拼接偏移保持 0（ADR-0162 D2）。 */
        a->secs[k].file_off = a->asm86 ? 0
                                      : (lang_fmt_is_obj(a->format) ? 0 : off);
        if (!a->asm86) {
            off += a->secs[k].size;
        }
    }
}

/* 「名字 -> 下标」的排序表（ADR-0033 D2/D3）。
 *
 * 两处曾是「每项线性扫全表」：`global` 应用（每个声明扫一遍符号序）与
 * 重定位下标（每个重定位扫一遍全符号表），规模一上来就是二次。改成
 * 「排一次序 + 每项二分」，与 `reg_lookup`（ADR-0029）同一套路。
 * 名字指针借用，不复制；只排临时表，被索引的数组本身顺序不动。 */
typedef struct {
    const char *name;
    uint32_t    idx;
} NameIdx;

static int name_idx_cmp(const void *pa, const void *pb) {
    return strcmp(((const NameIdx *)pa)->name, ((const NameIdx *)pb)->name);
}

/* 把名字数组映射成排序下标表。skip_section 为真时跳过节符号：
 * 节名可能与用户符号同名，而节符号只经 sec_idx 引用，按名解析必须
 * 命中用户/extern 符号。返回的数组由调用方 free。 */
static NameIdx *name_idx_build(const LangObjSym *syms, size_t n,
                               bool skip_section, size_t *out_n) {
    *out_n = 0;
    if (n == 0) {
        return NULL;
    }
    NameIdx *map = (NameIdx *)xmalloc(n * sizeof *map);
    for (size_t k = 0; k < n; k++) {
        if (skip_section && syms[k].section_sym) {
            continue;
        }
        map[*out_n].name = syms[k].name;
        map[*out_n].idx = (uint32_t)k;
        (*out_n)++;
    }
    if (*out_n > 1) {
        qsort(map, *out_n, sizeof *map, name_idx_cmp);
    }
    return map;
}

static const NameIdx *name_idx_find(const NameIdx *map, size_t n,
                                    const char *name) {
    NameIdx key;
    key.name = name;
    key.idx = 0;
    return n ? (const NameIdx *)bsearch(&key, map, n, sizeof *map,
                                        name_idx_cmp)
             : NULL;
}

/* 重定位项 -> 最终符号下标：sec_idx >= 0 时为节符号（下标 1+sec_idx），
 * 否则在排序表里二分。 */
static uint32_t asm_reloc_sym_index(const AsmReloc *r, const NameIdx *map,
                                    size_t nmap) {
    if (r->sec_idx >= 0) {
        return (uint32_t)(1 + r->sec_idx);
    }
    const NameIdx *hit = name_idx_find(map, nmap, r->name);
    return hit ? hit->idx : 0; /* 未命中不可达：名字必然来自定义/声明表 */
}

/* 把汇编状态转换为目标对象 IR。
 * 符号表顺序：NULL → 节符号（按节序）→ 用户 LOCAL 符号（按出现序）
 * → 用户 GLOBAL 符号（按出现序）。 */
/* ================================================================
 * 清单（listing）渲染
 *
 * 格式（--list）：
 *   ; tatum listing for <input>
 *   ; format <bin|elf64>
 *   ; section <name>                     ← 段切换时出现
 *   <行号>  <地址>  <字节>                <源码>
 *
 * 约定：
 *   - 地址 = org + 文件拼接偏移 + 段内偏移；地址列宽取文件末尾的位宽
 *     （16 位模式 4 位、64 位模式 8 位），值超出列宽时自然变宽。
 *   - 字节列每行最多 8 个，超出部分续行（续行行号/地址留空）。
 *   - 源码是该语句的记号连接文本：标点前后按汇编习惯收紧空白，
 *     与 `--emit-asm` 的规范化文本（一律单空格）不完全相同。
 *   - nobits 段（res* 占位）的语句不产生字节，字节列留空。
 * ================================================================ */

#define LST_BYTES_PER_ROW 8
#define LST_BYTES_WIDTH   23 /* 8 字节十六进制加分隔空格：8*3-1 */
#define LST_LINE_WIDTH    5

/* 语句源码文本：记号之间单个空格，但逗号、冒号、点号、右括号、右方
 * 括号前不留空格，左括号、左方括号、点号后不留空格（与汇编源码习惯
 * 一致：`mov dx, msg`、`section .text`、`[bp+si]`）。 */
static void lst_stmt_src(const LangIrStmt *s, SBuf *out) {
    for (size_t j = 0; j < s->n; j++) {
        const char *t = s->v[j].text;
        if (j > 0) {
            const char *prev = s->v[j - 1].text;
            size_t      plen = strlen(prev);
            bool        prev_digit =
                plen > 0 && prev[plen - 1] >= '0' && prev[plen - 1] <= '9';
            /* 远指针的 `seg:off` 冒号后不留空格（ADR-0030 D5）；标签的
             * `label:` 后面要留一空格。二者靠冒号**之前**那个记号区分：
             * 远指针的段是数值字面量（首字符是数字），标签是名字。 */
            bool after_colon =
                strcmp(prev, ":") == 0 && j >= 2 &&
                s->v[j - 2].text[0] >= '0' && s->v[j - 2].text[0] <= '9';
            bool tight = strcmp(t, ",") == 0 || strcmp(t, ":") == 0 ||
                         after_colon || (strcmp(t, ".") == 0 && prev_digit) ||
                         strcmp(t, ")") == 0 || strcmp(t, "]") == 0 ||
                         strcmp(prev, "(") == 0 || strcmp(prev, "[") == 0 ||
                         strcmp(prev, ".") == 0;
            if (!tight) {
                sbuf_putc(out, ' ');
            }
        }
        sbuf_puts(out, t);
    }
}

static void lst_indent(SBuf *out, size_t n) {
    for (size_t i = 0; i < n; i++) {
        sbuf_putc(out, ' ');
    }
}

/* 一个引用位置（ADR-0062）：行 + 列 + 访问类（ADR-0065）。
 * 列号取标识符记号的起始列（1 起）。 */
typedef struct {
    int       line;
    int       col;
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
    int       line;
    int       col;
    RefAccess acc;
} SrcRef;

static int srcref_cmp(const void *pa, const void *pb) {
    const SrcRef *x = (const SrcRef *)pa;
    const SrcRef *y = (const SrcRef *)pb;
    if (x->line != y->line) {
        return (x->line > y->line) - (x->line < y->line);
    }
    const int cx = x->col < 0 ? 0 : x->col; /* 无列排在带列之前 */
    const int cy = y->col < 0 ? 0 : y->col;
    if (cx != cy) {
        return (cx > cy) - (cx < cy);
    }
    return (x->acc > y->acc) - (x->acc < y->acc);
}

typedef struct {
    const char *name;
    XrefPos    *refs; /* (行, 列) 升序，无重复（由 xrefs 的去重 + 排序键保证） */
    size_t      n;
    size_t      first_seen; /* 该符号首条引用在 xrefs 里的下标（并列时的次序） */
} XrefAgg;

/* 分组用的排序键：(名字, 行号, 列号)。分组后同名相邻、组内 (行,列) 已升序，
 * 于是「组内去重」与「逐组 qsort」都可以省掉（ADR-0034 D2 / ADR-0062 D4）。 */
typedef struct {
    const char *name;
    int         line;
    int         col;
    size_t      rec; /* xrefs 下标，用于求聚合的 first_seen */
} XrefOrder;

static int xref_order_cmp(const void *pa, const void *pb) {
    const XrefOrder *x = (const XrefOrder *)pa;
    const XrefOrder *y = (const XrefOrder *)pb;
    int              c = strcmp(x->name, y->name);
    if (c) {
        return c;
    }
    if (x->line != y->line) {
        return (x->line > y->line) - (x->line < y->line);
    }
    return (x->col > y->col) - (x->col < y->col);
}

/* 聚合排序：(最小引用行, 首次引用序)。第二个键不能省——原先的插入排序
 * 在最小行相等时保持创建序，只按最小行排会让「同一行引用两个符号」
 * （如 `dw A-B`）的输出次序变得不确定（ADR-0034 D3）。 */
static int xref_agg_cmp(const void *pa, const void *pb) {
    const XrefAgg *x = (const XrefAgg *)pa;
    const XrefAgg *y = (const XrefAgg *)pb;
    if (x->refs[0].line != y->refs[0].line) {
        return (x->refs[0].line > y->refs[0].line) -
               (x->refs[0].line < y->refs[0].line);
    }
    if (x->refs[0].col != y->refs[0].col) {
        return (x->refs[0].col > y->refs[0].col) -
               (x->refs[0].col < y->refs[0].col);
    }
    return (x->first_seen > y->first_seen) - (x->first_seen < y->first_seen);
}

/* 清单里的位置一律过一遍源位置表（ADR-0063 D5/D6）：输入带 `%line` 标记时
 * 给出源行，不带时原样返回 `.pp` 行号（既有 golden 因此零改动）。 */
static int src_line_of(const LangSrcMap *m, int pp_line) {
    const LangSrcMark *mk = lang_srcmap_find(m, pp_line);
    return mk ? mk->src_line : pp_line;
}

/* 该 `.pp` 行的引用是否落在宏体内；是则列号没有源意义（ADR-0063 D6）。
 * 不能由「链非空」推出来：顶层 `%rep` 的链只有 `@n`，它的列号有效
 * （ADR-0064 D4）。 */
static bool src_in_macro(const LangSrcMap *m, int pp_line) {
    const LangSrcMark *mk = lang_srcmap_find(m, pp_line);
    return mk && mk->in_macro;
}

static void render_listing_symbols(const Asm *a, const LangSrcMap *smap,
                                   SBuf *out, int addr_w) {
    size_t name_w = 16;
    size_t sec_w = 4;
    for (size_t k = 0; k < a->n_sym_order; k++) {
        size_t l = strlen(a->sym_order[k].name);
        if (l > name_w) {
            name_w = l;
        }
        int sec = a->sym_order[k].section;
        if (sec >= 0) {
            size_t sl = strlen(a->secs[sec].name);
            if (sl > sec_w) {
                sec_w = sl;
            }
        }
    }

    /* 符号表：定义行从符号表里取（sym_order 只记段与偏移）。
     * 空表只留一行计数，不打空表头——空表头看着像坏了。 */
    size_t n_def = 0;
    for (size_t k = 0; k < a->n_sym_order; k++) {
        if (a->sym_order[k].section >= 0) {
            n_def++;
        }
    }
    sbuf_printf(out, "\n; symbols (%zu)\n", n_def);
    if (n_def > 0) {
        sbuf_printf(out, "%-*s  %-*s  %-*s  %s\n", (int)name_w, "name", addr_w,
                    "value", (int)sec_w, "sec", "line");
    }
    for (size_t k = 0; k < a->n_sym_order; k++) {
        const LangObjSym *sy = &a->sym_order[k];
        if (sy->section < 0) {
            continue;
        }
        const LangSymbol *def = lang_symtab_find(&a->syms, sy->name);
        uint64_t          v =
            a->org_base + a->secs[sy->section].file_off + sy->offset;
        sbuf_printf(out, "%-*s  %0*" PRIX64 "  %-*s  %d\n", (int)name_w,
                    sy->name, addr_w, v, (int)sec_w,
                    a->secs[sy->section].name,
                    def ? src_line_of(smap, def->line) : 0);
    }

    /* 交叉引用：按符号聚合。xrefs 已按 (名字, 行) 去重（ADR-0034 D1），
     * 这里把下标按 (名字, 行) 排一次，同名相邻即为一组——组内行号天然
     * 升序且无重复，不必再查重、也不必逐组 qsort（ADR-0034 D2）。 */
    XrefOrder *ord = NULL;
    if (a->n_xrefs > 0) {
        ord = (XrefOrder *)xmalloc(a->n_xrefs * sizeof *ord);
        for (size_t k = 0; k < a->n_xrefs; k++) {
            ord[k].name = a->xrefs[k].name;
            ord[k].line = a->xrefs[k].line;
            ord[k].col = a->xrefs[k].col;
            ord[k].rec = k;
        }
        qsort(ord, a->n_xrefs, sizeof *ord, xref_order_cmp);
    }
    XrefAgg *aggs = NULL;
    size_t   n_aggs = 0, cap_aggs = 0;
    for (size_t k = 0; k < a->n_xrefs;) {
        size_t end = k + 1;
        while (end < a->n_xrefs && strcmp(ord[end].name, ord[k].name) == 0) {
            end++;
        }
        if (n_aggs == cap_aggs) {
            size_t ncap = cap_aggs ? cap_aggs * 2 : 8;
            aggs = (XrefAgg *)xrealloc(aggs, ncap * sizeof *aggs);
            cap_aggs = ncap;
        }
        XrefAgg *g = &aggs[n_aggs++];
        g->name = ord[k].name;
        g->n = end - k;
        g->refs = (XrefPos *)xmalloc(g->n * sizeof *g->refs);
        g->first_seen = ord[k].rec;
        for (size_t q = k; q < end; q++) {
            g->refs[q - k].line = ord[q].line;
            g->refs[q - k].col = ord[q].col;
            g->refs[q - k].acc = a->xrefs[ord[q].rec].acc;
            if (ord[q].rec < g->first_seen) {
                g->first_seen = ord[q].rec;
            }
        }
        k = end;
    }
    free(ord);
    /* 按最小引用行升序：与清单自上而下的阅读顺序一致。 */
    if (n_aggs > 1) {
        qsort(aggs, n_aggs, sizeof *aggs, xref_agg_cmp);
    }

    sbuf_printf(out, "\n; xref (%zu)\n", n_aggs);
    if (n_aggs > 0) {
        sbuf_printf(out, "%-*s  %s\n", (int)name_w, "symbol", "refs");
    }
    for (size_t k = 0; k < n_aggs; k++) {
        sbuf_printf(out, "%-*s  ", (int)name_w, aggs[k].name);
        /* 位置过源坐标后**重排一次**（ADR-0064 D6）：分组用的键是 `.pp`
         * 位置，映射到源坐标后顺序可能反过来（宏内行 9 落在宏外行 5 之前）。
         * 宏体内的引用只到行（列在展开文本里没有源意义），无列按列 0 排；
         * 映射后同一位置可能重复（宏体两处引用共用一个调用点），打印前再
         * 去一次——这是 xref 去重键的第三次应用（ADR-0034 D1 → ADR-0062
         * D3 → 本处）。 */
        SrcRef *refs = (SrcRef *)xmalloc(aggs[k].n * sizeof *refs);
        for (size_t q = 0; q < aggs[k].n; q++) {
            refs[q].line = src_line_of(smap, aggs[k].refs[q].line);
            refs[q].col = src_in_macro(smap, aggs[k].refs[q].line)
                              ? -1
                              : aggs[k].refs[q].col;
            refs[q].acc = aggs[k].refs[q].acc;
        }
        qsort(refs, aggs[k].n, sizeof *refs, srcref_cmp);
        int       prev_line = -1;
        int       prev_col = -1; /* -1 = 该条不带列 */
        RefAccess prev_acc = REF_ACC_NONE;
        bool      any = false;
        for (size_t q = 0; q < aggs[k].n; q++) {
            /* 同位置同访问只印一次；同位置上不同访问的两条都留（ADR-0065
             * D5：宏体里的读与写会映射到同一个调用点行）。 */
            if (any && refs[q].line == prev_line && refs[q].col == prev_col &&
                refs[q].acc == prev_acc) {
                continue;
            }
            const char *acc_text = ref_access_text(refs[q].acc);
            if (refs[q].col < 0) {
                sbuf_printf(out, any ? ", %d %s" : "%d %s", refs[q].line,
                            acc_text);
            } else {
                sbuf_printf(out, any ? ", %d:%d %s" : "%d:%d %s",
                            refs[q].line, refs[q].col, acc_text);
            }
            any = true;
            prev_line = refs[q].line;
            prev_col = refs[q].col;
            prev_acc = refs[q].acc;
        }
        free(refs);
        sbuf_putc(out, '\n');
        free(aggs[k].refs);
    }
    free(aggs);
}

/* 统计附录（ADR-0060 / TC-091）：每段一行 + 总计一行。
 *
 * 口径（ADR-0060 D2）：`size` 是字节，其余三列都是「条」。`stmts` 是
 * **展开后**落进该段的语句数，与清单行一一对应；`insns` 是类别为指令的
 * 语句数；`data` 是数据声明语句数（`db`/`dw`/`dd`/`dq`/`float`/`double`）。
 * 差额 = 布局类语句（`section`/`org`/`align`/`global`/`extern`/`type`/
 * `res*`/`bits`/`cpu`/纯标签行）。
 *
 * 段号无效的记录（第一趟失败的语句，`sec == -1`）计入总计但不进任何段行，
 * 所以**总计可能大于各行之和**——那正是「有语句没归到段」的意思。
 * `nobits` 段与空段照列：前者 `size` 有值而两条为 0，后者全 0。 */
static void render_listing_stats(const Asm *a, const LangIr *ir, SBuf *out,
                                 int addr_w) {
    size_t nsec = a->n_secs;
    size_t *stmts = (size_t *)xmalloc((nsec ? nsec : 1) * sizeof *stmts);
    size_t *insns = (size_t *)xmalloc((nsec ? nsec : 1) * sizeof *insns);
    size_t *data = (size_t *)xmalloc((nsec ? nsec : 1) * sizeof *data);
    memset(stmts, 0, (nsec ? nsec : 1) * sizeof *stmts);
    memset(insns, 0, (nsec ? nsec : 1) * sizeof *insns);
    memset(data, 0, (nsec ? nsec : 1) * sizeof *data);

    size_t t_stmts = 0, t_insns = 0, t_data = 0;
    for (size_t i = 0; i < ir->n; i++) {
        const LstRec *r = &a->list[i];
        const bool    ok = (r->sec >= 0) && ((size_t)r->sec < nsec);
        const bool    is_data = (r->kind == LST_KIND_DATA);
        const bool    is_insn = (r->kind == LST_KIND_INSN) && r->b_len > 0;
        t_stmts++;
        t_insns += is_insn ? 1 : 0;
        t_data += is_data ? 1 : 0;
        if (ok) {
            stmts[r->sec]++;
            insns[r->sec] += is_insn ? 1 : 0;
            data[r->sec] += is_data ? 1 : 0;
        }
    }

    size_t name_w = 16;
    for (size_t k = 0; k < nsec; k++) {
        size_t l = strlen(a->secs[k].name);
        if (l > name_w) {
            name_w = l;
        }
    }

    sbuf_printf(out, "\n; stats (%zu section%s)\n", nsec,
                nsec == 1 ? "" : "s");
    if (nsec > 0) {
        sbuf_printf(out, "%-*s  %-*s  %5s  %5s  %5s\n", (int)name_w, "name",
                    addr_w, "size", "stmts", "insns", "data");
        uint64_t t_size = 0;
        for (size_t k = 0; k < nsec; k++) {
            t_size += a->secs[k].size;
            sbuf_printf(out, "%-*s  %0*" PRIX64 "  %5zu  %5zu  %5zu\n",
                        (int)name_w, a->secs[k].name, addr_w,
                        a->secs[k].size, stmts[k], insns[k], data[k]);
        }
        sbuf_printf(out, "%-*s  %0*" PRIX64 "  %5zu  %5zu  %5zu\n",
                    (int)name_w, "; total", addr_w, t_size, t_stmts, t_insns,
                    t_data);
    } else {
        sbuf_printf(out, "%-*s  %0*" PRIX64 "  %5zu  %5zu  %5zu\n",
                    (int)name_w, "; total", addr_w, (uint64_t)0, t_stmts,
                    t_insns, t_data);
    }
    free(stmts);
    free(insns);
    free(data);
}

/* 源位置表里出现过的不同源文件数（0 表示没有标记）。`*first` 给出第一个。 */
static size_t smap_sources(const LangSrcMap *m, const char **first) {
    const char *prev = NULL;
    size_t      n = 0;
    for (size_t i = 0; i < m->n; i++) {
        const char *f = m->v[i].file;
        if (!f || (prev && strcmp(prev, f) == 0)) {
            prev = f;
            continue;
        }
        if (n++ == 0) {
            *first = f;
        }
        prev = f;
    }
    return n;
}

static void render_listing(const Asm *a, const LangIr *ir, SBuf *out) {
    const LangSrcMap *smap = &ir->srcmap;
    const char       *src0 = NULL;
    const size_t      n_src = smap_sources(smap, &src0);

    sbuf_printf(out, "; tatum listing for %s",
                a->file ? a->file : "<input>");
    /* 有标记才补源文件（ADR-0063 D7）：无标记时表头一字不动，既有 golden
     * 零改动。多源（%include）时只点第一个，其余在中途用 `; source` 标出。
     * 流水线模式（ADR-0071 D8）下喂给 lang 的输入名就是源文件本身，此时
     * `(source ...)` 会与 `for ...` 重复同一路径，整个后缀省略。 */
    const bool src_is_input = src0 && a->file && strcmp(src0, a->file) == 0;
    if (!src_is_input) {
        if (n_src == 1) {
            sbuf_printf(out, " (source %s)", src0);
        } else if (n_src > 1) {
            sbuf_printf(out, " (source %s +%zu more)", src0, n_src - 1);
        }
    }
    sbuf_putc(out, '\n');
    sbuf_printf(out, "; format %s\n",
                lang_fmt_name(a->format));

    /* 地址列宽按文件末尾的位宽决定：同一份清单内列宽一致，便于逐行对照 */
    const int addr_w = (a->bits == 16) ? 4 : 8;

    int         last_sec = -2; /* -1 也合法：尚未进入任何段 */
    const char *last_src = n_src ? src0 : NULL; /* 中途换源文件时打一行 */
    for (size_t i = 0; i < ir->n; i++) {
        const LangIrStmt  *s = &ir->v[i];
        const LstRec      *r = &a->list[i];
        const LangSrcMark *mk = lang_srcmap_find(smap, s->line);
        const int          row_line = mk ? mk->src_line : s->line;

        /* 第一趟失败的语句（ADR-0039 D5 继续收错之后可能出现）记录停在初值
         * 上：sec = -1、无地址无字节。段号只在这里越界一次判定，下面沿用。 */
        const bool has_sec = r->sec >= 0 && (size_t)r->sec < a->n_secs;

        if (mk && mk->file && (!last_src || strcmp(last_src, mk->file) != 0)) {
            sbuf_printf(out, "; source %s\n", mk->file);
            last_src = mk->file;
        }

        if (r->sec != last_sec) {
            if (has_sec) {
                sbuf_printf(out, "; section %s\n", a->secs[r->sec].name);
            }
            last_sec = r->sec;
        }

        uint64_t addr = r->base;
        if (has_sec) {
            addr += a->secs[r->sec].file_off + r->off;
        }
        const unsigned char *bytes = NULL;
        size_t               n = 0;
        if (has_sec && r->b_len > 0) {
            bytes = (const unsigned char *)a->secs[r->sec].bytes.data +
                    r->b_off;
            n = r->b_len;
        }

        SBuf src;
        sbuf_init(&src);
        lst_stmt_src(s, &src);

        size_t rows = (n + LST_BYTES_PER_ROW - 1) / LST_BYTES_PER_ROW;
        if (rows == 0) {
            rows = 1;
        }
        for (size_t row = 0; row < rows; row++) {
            if (row == 0) {
                sbuf_printf(out, "%*d", LST_LINE_WIDTH, row_line);
                sbuf_puts(out, "  ");
                sbuf_printf(out, "%0*" PRIX64, addr_w, addr);
            } else {
                lst_indent(out, LST_LINE_WIDTH + 2 + (size_t)addr_w);
            }
            sbuf_puts(out, "  ");

            SBuf hex;
            sbuf_init(&hex);
            for (size_t j = row * LST_BYTES_PER_ROW;
                 j < n && j < (row + 1) * LST_BYTES_PER_ROW; j++) {
                if (j > row * LST_BYTES_PER_ROW) {
                    sbuf_putc(&hex, ' ');
                }
                sbuf_printf(&hex, "%02X", bytes[j]);
            }
            if (hex.len > 0) {
                sbuf_putn(out, hex.data, hex.len);
            }
            sbuf_free(&hex);

            if (row == 0 && src.len > 0) {
                size_t hexlen = n > LST_BYTES_PER_ROW
                                    ? LST_BYTES_WIDTH
                                    : (n ? n * 3 - 1 : 0);
                if (hexlen < LST_BYTES_WIDTH) {
                    lst_indent(out, LST_BYTES_WIDTH - hexlen);
                }
                sbuf_puts(out, "  ");
                sbuf_putn(out, src.data, src.len);
                /* ADR-0106 D4：「有大小、没字节」的行（nobits 段的 `res*`、
                 * 段内 `align`）把占用量写出来。`size` 取第一趟布局的结果，
                 * 与地址列同源——`resb 4*N` 与 `align` 的填充量只有布局后
                 * 才确定，按源码里的数量重算会算错。只在 `b_len == 0` 时
                 * 追加：有字节的行由字节列说明长度，再加一遍是噪声。 */
                if (r->b_len == 0 && r->size > 0) {
                    sbuf_printf(out, "  ; 占 %" PRIu64 " 字节", r->size);
                }
                /* 宏展开来源（ADR-0063 D5）：只标在语句首行，跟在源码文本
                 * 之后，不参与列对齐——末列追加不影响前面的列。 */
                if (mk && mk->chain) {
                    sbuf_printf(out, "  ; <- %s", mk->chain);
                }
            }
            sbuf_putc(out, '\n');
        }
        sbuf_free(&src);
    }

    render_listing_symbols(a, smap, out, addr_w);
    render_listing_stats(a, ir, out, addr_w);
}

/* ASM86 绝对段的 ROM 映像（ADR-0162 D4）。把各绝对段的初始化区间复制到
 * 一个连续窗口，替换所有节缓冲；随后既有的 bin writer 直接输出该窗口。
 * 无 `--rom-size` 时按 [最小初始化地址, 最大结束地址] 紧凑输出。 */
static bool asm86_build_rom(Asm *a, const LangAsmOptions *opt) {
    uint64_t min_addr = 0, max_addr = 0;
    bool     have = false;

    for (size_t k = 0; k < a->n_secs; k++) {
        Section *s = &a->secs[k];
        if (!s->absolute || !s->has_init) {
            continue;
        }
        uint64_t start = s->abs_base + s->first_init;
        uint64_t end = s->abs_base + s->size;
        if (!have) {
            min_addr = start;
            max_addr = end;
            have = true;
        } else {
            if (start < min_addr) {
                min_addr = start;
            }
            if (end > max_addr) {
                max_addr = end;
            }
        }
    }
    if (!have) {
        return true;
    }

    uint64_t size = opt ? opt->rom_size : 0;
    uint64_t win_start = min_addr;
    uint64_t win_len = max_addr - min_addr;
    if (size > 0) {
        if ((size & (size - 1)) != 0) {
            diag_error_c_at("AS263", a->file, 0, 0,
                            "ROM size must be a power of two");
            return false;
        }
        win_start = (min_addr / size) * size;
        win_len = size;
        if (max_addr > win_start + win_len) {
            diag_error_c_at("AS262", a->file, 0, 0,
                            "initialised segments do not fit in the ROM window "
                            "[0x%llX, 0x%llX)",
                            (unsigned long long)win_start,
                            (unsigned long long)(win_start + win_len));
            return false;
        }
    }

    /* 初始化区间不得重叠：两个绝对段写到同一物理字节是源错误。 */
    for (size_t i = 0; i < a->n_secs; i++) {
        Section *si = &a->secs[i];
        if (!si->absolute || !si->has_init) {
            continue;
        }
        uint64_t b0 = si->abs_base + si->first_init;
        uint64_t e0 = si->abs_base + si->size;
        for (size_t j = i + 1; j < a->n_secs; j++) {
            Section *sj = &a->secs[j];
            if (!sj->absolute || !sj->has_init) {
                continue;
            }
            uint64_t b1 = sj->abs_base + sj->first_init;
            uint64_t e1 = sj->abs_base + sj->size;
            if (b0 < e1 && b1 < e0) {
                diag_error_c_at("AS262", a->file, 0, 0,
                                "absolute segments '%s' and '%s' overlap in the "
                                "ROM image",
                                si->name, sj->name);
                return false;
            }
        }
    }

    unsigned char fill = 0;
    if (opt && opt->rom_fill_set) {
        fill = (unsigned char)(opt->rom_fill & 0xFF);
    } else if (size > 0) {
        fill = 0xFF;
    }

    SBuf img;
    sbuf_init(&img);
    sbuf_fill(&img, fill, win_len);

    for (size_t k = 0; k < a->n_secs; k++) {
        Section *s = &a->secs[k];
        if (!s->absolute || !s->has_init) {
            continue;
        }
        uint64_t off = s->abs_base + s->first_init - win_start;
        uint64_t n = s->size - s->first_init;
        if (s->first_init + n > s->bytes.len) {
            n = s->bytes.len > s->first_init ? s->bytes.len - s->first_init : 0;
        }
        if (n > 0 && off + n <= img.len) {
            memcpy(img.data + off, s->bytes.data + s->first_init, (size_t)n);
        }
    }
    if (opt && opt->rom_checksum && img.len > 0) {
        unsigned sum = 0;
        for (size_t i = 0; i + 1 < img.len; i++) {
            sum += (unsigned char)img.data[i];
        }
        img.data[img.len - 1] = (char)((0u - sum) & 0xFFu);
    }

    /* 清空原有节：符号仍保留（bin 不消费），只留一个映像节。 */
    for (size_t k = 0; k < a->n_secs; k++) {
        sbuf_free(&a->secs[k].bytes);
        sbuf_init(&a->secs[k].bytes);
        a->secs[k].size = 0;
        a->secs[k].has_init = false;
        a->secs[k].first_init = 0;
    }
    int idx = sec_ensure(a, ".rom");
    Section *rs = &a->secs[idx];
    rs->type = LANG_SEC_PROGBITS;
    rs->size = win_len;
    rs->absolute = false;
    rs->has_init = true;
    rs->first_init = 0;
    rs->abs_base = win_start;
    rs->bytes = img;
    a->cur = idx;
    return true;
}

static void asm_finalize_obj(Asm *a, LangObj *obj) {
    obj->bin_section_align = a->nasm && a->format == LANG_FMT_BIN;
    obj->org_base = obj->bin_section_align ? a->org_base : 0;
    for (size_t k = 0; k < a->n_secs; k++) {
        Section  *s = &a->secs[k];
        int       idx = lang_obj_add_section(obj, s->name);
        LangObjSection *os = &obj->secs[(size_t)idx];
        os->type = s->type;
        os->flags = s->flags;
        /* ADR-0082：bin 的节间对齐只认 `section align=`，不把节内
         * `align N` 伪指令的最大对齐混进来（NASM 的 outbin 也只读
         * 节属性）；对象格式仍维持 sh_addralign 的既有口径。 */
        if (obj->bin_section_align) {
            os->align = s->attr_align;
        } else {
            os->align = s->attr_align > s->max_align ? s->attr_align
                                                     : s->max_align;
        }
        os->align_declared = s->align_declared;
        os->size = s->size;
        os->bytes = s->bytes;
        sbuf_init(&s->bytes); /* 所有权移交，asm_dispose 不再释放内容 */
    }
    lang_obj_add_sym(obj, "", -1, 0, false, false); /* NULL 符号 */
    for (size_t k = 0; k < a->n_secs; k++) {
        lang_obj_add_sym(obj, a->secs[k].name, (int)k, 0, false, true);
    }
    for (int pass = 0; pass < 2; pass++) {
        for (size_t k = 0; k < a->n_sym_order; k++) {
            LangObjSym *rec = &a->sym_order[k];
            if ((pass == 0) == rec->global) { /* pass0=LOCAL, pass1=GLOBAL */
                continue;
            }
            size_t si = lang_obj_add_sym(obj, rec->name, rec->section,
                                         rec->offset, rec->global, false);
            obj->syms[si].sym_type = rec->sym_type;
            /* 默认 bind 已由 lang_obj_add_sym 按 global 派生；只有 weak 这类
             * 显式非 LOCAL 声明才覆盖（ADR-0093 D4）。 */
            if (rec->bind != LANG_BIND_LOCAL) {
                obj->syms[si].bind = rec->bind;
            }
            obj->syms[si].vis = rec->vis;
            obj->syms[si].private_extern = rec->private_extern;
        }
    }
    /* 重定位转换必须在符号表就绪后：普通/外部符号按名解析下标。
     * 名字表只建一次，循环内二分（ADR-0033 D3）。 */
    size_t  reloc_map_n = 0;
    NameIdx *reloc_map = name_idx_build(obj->syms, obj->n_syms, true,
                                        &reloc_map_n);
    for (size_t k = 0; k < a->n_secs; k++) {
        Section *s = &a->secs[k];
        for (size_t r = 0; r < s->n_relocs; r++) {
            lang_obj_add_reloc(obj, (int)k, s->relocs[r].offset,
                               s->relocs[r].type, s->relocs[r].addend,
                               asm_reloc_sym_index(&s->relocs[r], reloc_map,
                                                   reloc_map_n));
        }
    }
    free(reloc_map);
}

/* 表达式是否引用 extern（符号不在定义表；非法符号由正式趟报错）。 */
static bool expr_refs_extern(const Asm *a, const LangExpr *e) {
    switch (e->kind) {
    case LANG_EXPR_IDENT:
        return lang_symtab_find(&a->syms, e->u.text) == NULL;
    case LANG_EXPR_WRT:
        /* `call/jmp sym wrt ..gotpc` 的左侧仍是外部符号判定的对象；
         * 漏掉这一支会把带修饰的外部目标误判成本地标签（ADR-0090）。 */
        return expr_refs_extern(a, e->u.wrt.expr);
    case LANG_EXPR_UNARY:
        return expr_refs_extern(a, e->u.unary.operand);
    case LANG_EXPR_BINARY:
        return expr_refs_extern(a, e->u.binary.lhs) ||
               expr_refs_extern(a, e->u.binary.rhs);
    default:
        return false;
    }
}

/* 判定分支位移：逐个检查 short 分支的目标是否落在 rel8 内，放不下就升级
 * 布局（单调增长，保证收敛）：cpu 有 386 时升级为近分支（1），没有时升级
 * 为展开（2，短跳 + jmp rel16）。*changed 表示本轮是否新增了非短分支。 */
static bool relax_check_branches(Asm *a, int *branch_near, bool *changed) {
    bool ok = true;

    *changed = false;
    /* 目标表达式中的 `$` 必须按分支自身位置求值（与第二趟一致），
     * 而不是 asm_pass 结束后 a->cur 指向的节末尾。 */
    a->has_cur_override = true;
    for (size_t k = 0; k < a->n_branches; k++) {
        const BranchRec *rec = &a->branches[k];
        if (branch_near[rec->stmt] != 0) {
            continue;
        }
        /* elf64：extern 目标固定 near（链接期才知距离） */
        if (lang_fmt_is_obj(a->format) && expr_refs_extern(a, rec->target)) {
            branch_near[rec->stmt] = 1;
            *changed = true;
            continue;
        }
        a->cur_override =
            (int64_t)(a->org_base + a->secs[rec->sec].file_off + rec->off);
        int64_t target;
        if (!asm_eval(a, rec->target, &target, REF_ACC_ADDR)) {
            /* 恢复（ADR-0039 D5）：累计而不是首错返回，让同一轮里的
             * 多个未定义分支目标一次报全。 */
            ok = false;
            continue;
        }
        uint64_t insn_addr =
            a->org_base + a->secs[rec->sec].file_off + rec->off;
        int64_t next = (int64_t)insn_addr + (int64_t)rec->size;
        int64_t disp = target - next;
        if (!value_fits(disp, 8, true)) {
            /* 有 386 就升级成 0F 8x 的近分支；没有就展开成短跳 + rel16。 */
            branch_near[rec->stmt] = rec->expand ? 2 : 1;
            *changed = true;
        }
    }
    return ok;
}

/* ASM86 相位决策（ADR-0162 D3）：第一趟把所有前向 `JMP` 记成 3 字节相位槽，
 * 这里按「目标标签与分支语句是否同一 PROC/ENDP 段」决定第二趟的定形：
 * 同段用 `EB rel8 90`（branch_near = 3），跨段用 `E9 rel16`（= 1）。目标在
 * 整趟结束时仍不是已定义标签（例如 EQU 常量）时同样按近分支，与第一趟的
 * 3 字节占位保持一致。显式 `SHORT`/`NEAR` 不进入相位表。 */
static void asm86_phase_check(Asm *a, int *branch_near, bool *changed) {
    if (!a->compat_asm86 || !branch_near) {
        return;
    }
    for (size_t k = 0; k < a->n_phase; k++) {
        size_t stmt = a->phase[k].stmt;
        int    want =
            (asm86_epoch_find(a, a->phase[k].name) == a->phase[k].epoch) ? 3 : 1;
        if (branch_near[stmt] != want) {
            branch_near[stmt] = want;
            *changed = true;
        }
    }
}

/* 分配并初始化清单记录表。`sec` 一律置 -1（尚未进入任何段）而不是 memset
 * 的 0：0 是个合法段号，而第一趟失败的语句（ADR-0039 D5 继续收错之后可能
 * 出现）记录就停在初值上——渲染时拿 `a->secs[0]` 取段名，若连第一段都还没
 * 建出来就会解引用 NULL。 */
static LstRec *list_new(size_t nstmt) {
    LstRec *list = (LstRec *)xmalloc(nstmt * sizeof *list);

    memset(list, 0, nstmt * sizeof *list);
    for (size_t i = 0; i < nstmt; i++) {
        list[i].sec = -1;
    }
    return list;
}

/* 松弛一轮：建 Asm、跑一次完整的第一趟、定节偏移，再判定分支位移。
 *
 * 这一轮产出的布局**可能是最终布局**（`*changed` 为假时），所以 Asm 交给
 * 调用方而不是就地销毁：末轮直接当第一趟用（ADR-0036）。清单与 xref 也
 * 必须在这一轮内就绪，否则复用时清单没有语句地址。 */
static bool relax_step(const char *file, LangPool *pool, const LangIr *ir,
                       int *branch_near, bool *failed_stmt,
                       LangAsmFormat format, int number_overflow, int max_rep,
                       int nasm, int asm86, int compat_asm86, int bin_gap_fill,
                       const char *const *include_dirs,
                       int n_include_dirs, bool want_list, bool *changed,
                       Asm *out) {
    asm_init(out, file, pool, branch_near, failed_stmt, format, number_overflow,
             max_rep, nasm, asm86, compat_asm86, bin_gap_fill, include_dirs,
             n_include_dirs);
    out->collect_branches = true;
    out->pass = 1;
    if (want_list) {
        out->want_list = true;
        out->list = list_new(ir->n ? ir->n : 1);
    }

    *changed = false;
    if (!asm_pass(out, ir)) {
        return false;
    }
    assign_file_off(out);
    /* ASM86 相位槽先定形（前向 JMP 恒为 3 字节），再让默认松弛处理其余
     * 分支；两者都写 branch_near，相位槽用 3 与默认的 0/1/2 区分。 */
    asm86_phase_check(out, branch_near, changed);
    bool rel_changed = false;
    if (!relax_check_branches(out, branch_near, &rel_changed)) {
        return false;
    }
    *changed = *changed || rel_changed;
    return true;
}

void lang_asm_spans_free(LangAsmSpans *spans) {
    if (!spans) {
        return;
    }
    for (size_t i = 0; i < spans->n; i++) {
        free((void *)spans->v[i].bytes);
    }
    free(spans->v);
    spans->v = NULL;
    spans->n = 0;
    spans->cap = 0;
}

static void spans_push(LangAsmSpans *spans, const LangAsmSpan *sp) {
    if (spans->n == spans->cap) {
        size_t       ncap = spans->cap ? spans->cap * 2 : 64;
        LangAsmSpan *nv = (LangAsmSpan *)realloc(spans->v, ncap * sizeof *nv);
        if (!nv) {
            diag_oom();
        }
        spans->v = nv;
        spans->cap = ncap;
    }
    spans->v[spans->n++] = *sp;
}

/* 逐语句导出地址与字节（ADR-0052 D5）。
 *
 * 数据源是与 `-l` 清单同一份 LstRec，所以 addr 与清单地址列同算法，
 * 不需要再解析清单文本。字节来自 obj 的节缓冲（asm_finalize_obj 已把节
 * 缓冲所有权移交 obj，节下标在两侧一致——reloc 转换同样依赖这一点），
 * 但**复制一份**给调用方：上层往往马上 lang_obj_free，指针不能借用。
 * 语句不产出字节时只填 line/sec，addr 留 0、len 取 0。 */
static void collect_spans(const Asm *a, const LangObj *obj, const LangIr *ir,
                          LangAsmSpans *spans) {
    for (size_t i = 0; i < ir->n; i++) {
        const LstRec *r = &a->list[i];
        LangAsmSpan   sp;

        sp.line = ir->v[i].line;
        sp.sec = r->sec;
        sp.addr = 0;
        sp.len = 0;
        sp.bytes = NULL;
        if (r->sec >= 0 && (size_t)r->sec < a->n_secs) {
            sp.addr = a->org_base + a->secs[r->sec].file_off + r->off;
            if (r->b_len > 0 && (size_t)r->sec < obj->n_secs) {
                unsigned char *copy = (unsigned char *)malloc(r->b_len);
                if (!copy) {
                    diag_oom();
                }
                memcpy(copy,
                       obj->secs[r->sec].bytes.data + r->b_off,
                       r->b_len);
                sp.len = r->b_len;
                sp.bytes = copy;
            }
        }
        spans_push(spans, &sp);
    }
}

bool lang_asm_assemble(const char *file, const LangIr *ir,
                       const LangAsmOptions *opt, LangPool *pool,
                       LangObj *obj) {
    size_t nstmt = ir->n ? ir->n : 1;
    /* `%pragma macho subsections_via_symbols`（ADR-0094 D2）：NASM 在这个
     * pragma 里同时关掉 jmp-match，`jmp`/`jcc` 一律按近形发射、不再缩短。
     * 实现上把松弛表的初值写成 1（近形）——`relax_check_branches()` 见到
     * 非 0 就整条跳过，于是既不升级也不降级。显式 `short`/`near`
     * （`br_dist`）在 `emit_branch_form()` 里先于本表判定，`call` 与
     * `loop`/`jcxz` 一族不走本表，两者都不受影响（实测见 ADR-0094 §2.4）。 */
    bool   ssvs = opt && opt->macho_subsections_via_symbols != 0;
    int   *branch_near = (int *)xmalloc(nstmt * sizeof *branch_near);
    for (size_t i = 0; i < nstmt; i++) {
        branch_near[i] = ssvs ? 1 : 0;
    }
    /* 第一趟报过错的语句：第二趟跳过，避免重复诊断（ADR-0039 D5）。 */
    bool  *failed_stmt = (bool *)xmalloc(nstmt * sizeof *failed_stmt);
    memset(failed_stmt, 0, nstmt * sizeof *failed_stmt);

    bool          relax = !(opt && opt->branch_relax == 1);
    LangAsmFormat format = opt ? opt->format : LANG_FMT_BIN;
    int           overflow = opt ? opt->number_overflow : 0;
    /* `times` 的重复上限（ADR-0073 D4）：与 `%rep` 共用 `--max-rep`，
     * 0 表示调用方没给，用公共默认（TATUM_DEFAULT_MAX_REP）。 */
    int           max_rep_opt = opt ? opt->max_rep : 0;
    /* NASM 方言（ADR-0074 D3）：只改 equ/section/裸内存/align/d16 的语义。 */
    int           nasm_opt = opt ? opt->nasm : 0;
    int           asm86_opt = opt ? opt->asm86 : 0;
    int           compat_opt = opt ? opt->compat_asm86 : 0;
    /* `--compat asm86` 下段内 `org` 空洞的填充字节：原 ASM86 用 0xFF
     * 补 `ORG` 前跳留下的空隙（1982 BIOS 的 0xE05A 处）。取 `--rom-fill`，
     * 只给 `--rom-size` 时为 0xFF；都没有则为 0（维持默认行为）。 */
    int           gap_fill = 0;
    if (opt && opt->rom_fill_set) {
        gap_fill = opt->rom_fill & 0xFF;
    } else if (opt && opt->rom_size) {
        gap_fill = 0xFF;
    }
    /* `incbin` 的搜索目录（ADR-0085 D4），借用调用方数组。 */
    const char *const *incdirs = opt ? opt->include_dirs : NULL;
    int           n_incdirs = opt ? opt->n_include_dirs : 0;
    SBuf         *listing = opt ? opt->listing : NULL;
    LangAsmSpans *spans = opt ? opt->spans : NULL;
    /* 清单与逐语句字节共用同一份布局记录：任一方需要就打开收集。 */
    bool          want_list = listing != NULL || spans != NULL;
    bool          ok = true;
    bool          have_layout = false; /* 松弛末轮的 Asm 已在 a 里 */
    /* 错误基线：第一趟恢复后据此判断「本轮是否新增错误」（ADR-0039 D5）。 */
    int           errs0 = diag_error_count();
    /* 全零的 Asm 可以安全 dispose（指针全 NULL、计数全 0）：失败路径上
     * 可能一轮都没跑完，最后仍要统一收尾。 */
    Asm           a = {0};

    /* 松弛轮：收敛时末轮布局就是最终布局，直接留下当第一趟用（ADR-0036）。
     * 未收敛则销毁本轮重建；失败则整体失败。 */
    if (relax) {
        int rounds = 0;
        for (;;) {
            if (rounds++ >= 1000) {
                diag_error_c("AS238", file, 0,
                             "branch relaxation did not converge");
                ok = false;
                break;
            }
            Asm      cur;
            bool     changed = false;
            if (!relax_step(file, pool, ir, branch_near, failed_stmt, format,
                            overflow, max_rep_opt, nasm_opt, asm86_opt,
                            compat_opt, gap_fill, incdirs, n_incdirs, want_list,
                            &changed, &cur)) {
                asm_dispose(&cur);
                free(cur.list);
                ok = false;
                break;
            }
            /* 恢复（ADR-0039 D5）：这一轮已经报过错就不再松弛——松弛轮会
             * 反复重跑第一趟，继续下去只会把同一批错误重复 N 次。直接采用
             * 本轮布局去跑第二趟，把「值/符号」类错误也收进来。 */
            if (diag_error_count() > errs0) {
                a = cur;
                have_layout = true;
                break;
            }
            if (!changed) {
                a = cur;
                have_layout = true;
                break;
            }
            asm_dispose(&cur);
            free(cur.list);
        }
    }

    /* 没有可用布局（关掉松弛，或松弛没跑起来）：单独跑一次第一趟。 */
    if (ok && !have_layout) {
        asm_init(&a, file, pool, (relax || compat_opt) ? branch_near : NULL,
                 failed_stmt, format, overflow, max_rep_opt, nasm_opt,
                 asm86_opt, compat_opt, gap_fill, incdirs, n_incdirs);
        if (want_list) {
            a.want_list = true;
            a.list = list_new(nstmt);
        }
        a.pass = 1;
        ok = asm_pass(&a, ir);
        /* 关掉松驰时仍要让 ASM86 相位槽定形（结构判定，不需要迭代）。 */
        if (ok && compat_opt) {
            bool dummy = false;
            asm86_phase_check(&a, branch_near, &dummy);
        }
    }

    /* 第一趟之后是否已有错：有错就跳过校验与 global 应用（它们会依据不可靠
     * 的布局报出伪错误），但仍跑第二趟收「值/符号」类错误；收完即失败。 */
    bool collect_more = ok && diag_error_count() > errs0;

    if (ok && !collect_more) {
        ok = asm_validate_decls(&a);
    }
    if (ok && !collect_more) {
        /* global 声明应用到出现序符号：符号序排一次、每个声明二分
         * （ADR-0033 D2）。排序只发生在临时下标表上，sym_order 的
         * 出现序不动——它决定对象文件里的符号顺序（ADR-0028）。 */
        if (a.n_globals > 0 && a.n_sym_order > 0) {
            size_t   gmap_n = 0;
            NameIdx *gmap = name_idx_build(a.sym_order, a.n_sym_order, false,
                                           &gmap_n);
            for (size_t i = 0; i < a.n_globals; i++) {
                const NameIdx *hit = name_idx_find(gmap, gmap_n,
                                                  a.global_decls[i].name);
                if (hit) {
                    a.sym_order[hit->idx].global = true;
                }
            }
            free(gmap);
        }
        /* `type` 声明同样应用到出现序符号（ADR-0046 §4）：与 global 走
         * 同一套「排一次序 + 每项二分」，但不共用 gmap——两者的声明表
         * 相互独立，共用只会让「零 global 但有 type」的白跑一趟排序。 */
        if (a.n_types > 0 && a.n_sym_order > 0) {
            size_t   tmap_n = 0;
            NameIdx *tmap = name_idx_build(a.sym_order, a.n_sym_order, false,
                                           &tmap_n);
            for (size_t i = 0; i < a.n_types; i++) {
                const NameIdx *hit = name_idx_find(tmap, tmap_n,
                                                  a.type_decls[i].name);
                if (!hit) {
                    continue;
                }
                const TypeDecl *td = &a.type_decls[i];
                LangObjSym     *rec = &a.sym_order[hit->idx];
                switch (td->kind) {
                case SYM_ATTR_TYPE:   rec->sym_type = td->type; break;
                case SYM_ATTR_BIND:   rec->bind = td->bind; break;
                case SYM_ATTR_VIS:    rec->vis = td->vis; break;
                default:              rec->private_extern = true; break;
                }
            }
            free(tmap);
        }
    }
    if (ok) {
        if (!have_layout) {
            assign_file_off(&a);
        }
        /* 第二趟前的状态重置（design-assembler-passes.md §3）。漏一项不是
         * 崩溃而是静默错值：`has_cur_override` 会把 `$` 钉在最后一个分支的
         * 位置，`cpu_*` 会让第二趟后半段沿用末条 cpu 设置。 */
        a.has_cur_override = false;
        a.cur_override = 0;
        a.cur = -1;
        a.last_label = NULL; /* 借用池，无需释放 */
        a.collect_branches = false;
        a.cpu_restricted = false;
        a.cpu_feat = cpu_feat_zero();
        a.cpu_name = "all";
        a.pass = 2;
        ok = asm_pass(&a, ir);
    }
    if (ok && listing) {
        render_listing(&a, ir, listing);
    }
    /* ASM86 绝对段：把初始化区间合成 ROM 映像（ADR-0162 D4）。必须在
     * 清单渲染之后，因为它会清空各节缓冲。 */
    if (ok && asm86_opt && format == LANG_FMT_BIN && !spans) {
        ok = asm86_build_rom(&a, opt);
    }
    if (ok) {
        asm_finalize_obj(&a, obj);
        obj->macho_subsections_via_symbols = ssvs;
        if (spans) {
            /* 必须在 finalize 之后：节缓冲此时已归 obj 所有 */
            collect_spans(&a, obj, ir, spans);
        }
    }

    asm_dispose(&a);
    free(a.list);
    free(branch_near);
    free(failed_stmt);
    /* 单一终局判据（ADR-0039 D5）：两趟里任何一处新增错误都算失败。
     * 恢复让 asm_pass 不再因单条语句失败而返回 false，所以这里必须自己判，
     * 否则「报了错却 exit 0、还写出产物」——比不恢复更糟。 */
    if (diag_error_count() > errs0) {
        ok = false;
    }
    return ok;
}
