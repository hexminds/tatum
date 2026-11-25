#ifndef TATUM_MACRO_H
#define TATUM_MACRO_H

#include "lexer.h"
#include <stdbool.h>
#include <stdint.h>

typedef enum {
    MK_LAZY,   /* %define / %idefine：用时展开 */
    MK_EAGER,  /* %xdefine / %ixdefine：定义时展开 */
    MK_NUM,    /* %assign 系列：定义时求值为 int64 */
    MK_MULTI,  /* %macro：多行宏，宏体存于 lines */
    MK_BUILTIN, /* 预定义宏（__FILE__/__LINE__/__COUNTER__）：展开时生成 */
    MK_ALIAS   /* %defalias：展开时改按 target 当前的定义展开 */
} MacroKind;

/* MK_BUILTIN 的具体内建项（0 表示非内建） */
typedef enum {
    BUILTIN_NONE = 0,
    BUILTIN_FILE = 1,    /* __FILE__：当前行源文件名，字符串 */
    BUILTIN_LINE = 2,    /* __LINE__：当前执行的逻辑行号，数值 */
    BUILTIN_COUNTER = 3, /* __COUNTER__：每次展开递增的计数，数值 */
    /* __?…?__ 标准宏族（ADR-0080 D1）：具体是哪一个看 Macro.stdmac，
     * 取值与形态由 stdmac_expand() 统一生成。与上面三个分开是因为
     * `__?LINE?__` 取**记号所在行**（宏体内是定义处），而 `__LINE__`
     * 取调用点行号——两条语义，不能共用一个 builtin（ADR-0080 D2）。 */
    BUILTIN_STDMAC = 4,
    /* 标准宏包依赖的 NASM 内建 token（ADR-0081 D4）：tatum 没有独立的
     * 表达式 token 层，改由带参/无参内建宏实现。 */
    BUILTIN_FLOATIZE = 5,    /* __?float*?__ / __?bfloat16?__：产整数位模式 */
    BUILTIN_FLOAT_SPECIAL = 6, /* __?Infinity?__/__?QNaN?__/__?SNaN?__ 标记 */
    BUILTIN_ILOG2 = 7,       /* __?ilog2*?__：整数对数 */
    BUILTIN_MASM_PTR = 8,    /* __?masm_ptr?__：内存引用标记 */
    BUILTIN_MASM_FLAT = 9    /* __?masm_flat?__：flat: 段标记 */
} MacroBuiltin;

typedef struct {
    char    *name;       /* i 变体存小写形式（存储键） */
    char    *decl_name;  /* 声明时的原始拼写（%?? 引用） */
    char    *target;     /* 仅 MK_ALIAS：被别名的宏名 */
    MacroKind kind;
    int      builtin;    /* 仅 MK_BUILTIN：MacroBuiltin */
    /* 仅 BUILTIN_STDMAC：`__?…?__` 里的名字（借用静态串，如 "FILE"）。
     * 与声明名分开是因为条件名大小写固定、且要能按族统一分派。 */
    const char *stdmac;
    bool     icase;
    bool     recursive;  /* %rmacro/%irmacro：允许递归调用 */
    int      nparams;    /* 单行宏形参个数；多行宏等于 max_params */
    int      paren_decl; /* 定义时是否书写了参数列表() */
    /* 仅单行宏：形参声明修饰符（ADR-0077 D9），按形参顺序一项一字节。
     * 1 = `&`（代入前展开再转引号字符串）、2 = `&&`（已是字符串不重复加引号）、
     * 4 = `!`（不剥空白与花括号）。NULL 表示全部无形修饰。 */
    unsigned char *param_mod;
    TokVec   body;       /* MK_NUM 时为空 */
    int64_t  value;      /* 仅 MK_NUM */
    /* 仅 MK_MULTI：%macro 捕获的宏体原始逻辑行（已去行尾，保留缩进） */
    char   **lines;
    int     *line_nos;   /* 每行在源文件中的定义行号（`__?LINE?__` 用） */
    char    *def_file;   /* 仅 MK_MULTI：定义时已生效的报告文件名（PP105 用） */
    int      def_off;    /* 仅 MK_MULTI：定义时的 %line 行号偏移（PP105 用） */
    size_t   n_lines;
    /* 仅 MK_MULTI：允许的实参个数范围（精确形式时 min == max） */
    int      min_params;
    int      max_params;   /* 无上界（`MIN-*` / `MIN+`）时为 INT_MAX */
    /* 仅 MK_MULTI：`MIN+` 贪婪形参——最后一个形参吸收剩余实参（ADR-0076 D2） */
    bool     greedy;
    /* 仅 MK_MULTI：可选参数默认值，按 MIN+1 起的参数位置顺序对应 */
    TokVec  *defaults;
    size_t   n_defaults;
} Macro;

typedef struct MacroStore MacroStore;

/* ms_put_multi 的结果 */
typedef enum {
    MS_PUT_ADDED = 0,       /* 新增一个重载定义 */
    MS_PUT_REPLACED,        /* 同参数范围重定义：替换旧定义 */
    MS_PUT_OVERLAP,         /* 参数范围与已有重载重叠：拒绝定义 */
    MS_PUT_CASE_CONFLICT    /* 同名重载的大小写敏感性不一致：拒绝定义 */
} MsPutMultiResult;

MacroStore *ms_new(void);
void        ms_free(MacroStore *ms);

/* 定义/替换宏（取得 m 的所有权）。返回 true 表示替换了旧定义。 */
bool ms_put(MacroStore *ms, Macro *m);
/* 定义或追加多行宏重载（取得 m 的所有权；拒绝时由调用方释放）。
 * 同一存储键下参数范围相同的定义替换旧定义，范围不重叠的定义作为
 * 重载共存；范围重叠返回 MS_PUT_OVERLAP（conflict_* 可选出冲突的
 * 已有范围），大小写敏感性不一致返回 MS_PUT_CASE_CONFLICT。 */
MsPutMultiResult ms_put_multi(MacroStore *ms, Macro *m, int *conflict_min,
                              int *conflict_max);
const Macro *ms_find(const MacroStore *ms, const char *name);
const Macro *ms_find_icase(const MacroStore *ms, const char *name);
/* 在 name 的多行宏定义中查找接受 nargs 个实参的版本。
 * *n_defs 返回同名定义数量（含精确与不敏感匹配；0 表示无定义）。 */
const Macro *ms_find_multi_args(const MacroStore *ms, const char *name,
                                int nargs, int *n_defs);
/* 删除（先精确匹配后不敏感匹配），未找到返回 false */
bool ms_remove(MacroStore *ms, const char *name);
/* 删除全部非多行宏定义（%clear）；返回删除条数 */
size_t ms_clear_single(MacroStore *ms);
/* 只删除别名定义（%clear defalias）；返回删除条数 */
size_t ms_clear_alias(MacroStore *ms);

Macro *macro_new(const char *name, MacroKind kind, bool icase, int nparams);
void   macro_free(Macro *m);

#endif /* TATUM_MACRO_H */
