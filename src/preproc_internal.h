/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef TATUM_PREPROC_INTERNAL_H
#define TATUM_PREPROC_INTERNAL_H

/* 预处理器内部共享模型与跨模块原型（TC-261 拆分后的单一内部头）。
 * 仅供 src/preproc*.c 使用；公共契约仍由 preproc.h 提供。 */

#include "preproc.h"

#include "cli.h"
#include "compat.h"
#include "diag.h"
#include "expr.h"
#include "nasm_use_pkgs.h"
#include "outfile.h"
#include "pragma.h"
#include "quote.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>

/* ---------------- 标准宏包表 `__?…?__`（ADR-0081 D1） ---------------- */

typedef struct {
    const char *name;
    const char *const *lines;
} UsePkg;

/* ================================================================
 * 宏参数解析与代入
 * ================================================================ */

typedef struct {
    TokVec *v;
    size_t n;
} ArgList;

/* 拥有所有权的字符串行集合（%macro/%rep 的宏体），并记录每行原始行号 */
typedef struct {
    char **v;
    int *ln;
    size_t n, cap;
} StrVec;

/* %rep 执行上下文：%exitrep 置位后立即结束所属循环 */
typedef struct RepFrame {
    struct RepFrame *prev;
    bool exit;
} RepFrame;

/* 多行宏执行上下文：参数可被 %rotate 重排 */
typedef struct MacroFrame {
    struct MacroFrame *prev;
    StrVec body;         /* 宏体行副本（避免定义在执行期间被重定义/删除） */
    ArgList args;        /* 补齐到 max_params 的实参列表（供 %N 与 %rotate） */
    char *name;          /* 存储键副本（递归检测与诊断） */
    char *declared;      /* 声明拼写副本（%??） */
    char *invoked;       /* 调用拼写副本（%?） */
    char *def_file_copy; /* 定义处文件名的帧内副本（防止宏重定义后悬空） */
    int nargs;           /* 形参个数上限（max_params） */
    int actual_nargs;    /* 补齐后的实参个数（%0 与 %{A:B} 的端点口径） */
    int min_params;      /* 本次调用命中的定义范围（重载/递归检测） */
    int max_params;
    unsigned long id; /* %% 局部标签序号 */
    bool exit;        /* %exitmacro 置位后立即结束本次宏展开 */
    char **locals;    /* %local 声明的局部标识符（strdup 拥有） */
    size_t n_locals, cap_locals;
    const char *file;
    int line;
} MacroFrame;

typedef struct TraceFrame {
    struct TraceFrame *prev;
    const char *name; /* 宏名；%rep 帧不使用 */
    const char *file;
    int line;
    int col;
    const char *def_file; /* 多行宏：定义时生效的报告文件名；否则 NULL */
    int def_off;          /* 多行宏：定义时的 %line 偏移，不随调用点变化 */
    int def_line;         /* 多行宏：当前宏体行的报告行号，逐行刷新 */
    int iteration;        /* > 0 表示多轮帧（当前迭代序号） */
    int iter_total;       /* 多轮帧的总轮数；0 = 未知（ADR-0106 D2） */
    bool single;          /* true：单行宏展开；false：多行宏调用 */
} TraceFrame;

/* `%limit` 的极限名表（ADR-0077 D8）。`__?NASM_LIMITS?__` 与 `%limit()`
 * 共用这一份（ADR-0080 D4）——两处各抄一份迟早对不上。 */
/* %limit(name[, which])：键名沿用 tatum `--max-*` 口径，未知键 → 0 */
struct PpLimit {
    const char *name;
    int64_t (*cur)(const PP *pp);
    int64_t def;
};

/* 形参声明修饰符（ADR-0077 D9 补）：`&` = 代入前展开再转引号字符串，
 * `&&` = 已经是字符串时不重复加引号，`!` = 不剥空白与花括号（tatum 的实参
 * 收集本来就剥离，见 ADR-0077 的偏离说明）。 */
#define PM_AMP 1u

#define PM_AMP2 2u

#define PM_BANG 4u

#define PM_GREEDY 8u /* `a+`：最后一个形参吸收剩余实参（ADR-0077 D9 补） */

/* ---------------- 宏包内建 token 的值计算（ADR-0081 D5/D6） ---------------- */

typedef struct {
    int sign;      /* 0/1 */
    int raw_exp;   /* double 的 11 位指数 */
    uint64_t frac; /* double 的 52 位尾数 */
    int special;   /* 0 = 有限；1 = Inf；2 = QNaN；3 = SNaN */
} F64Parts;

/* ================================================================
 * 条件指令（%if 系列）
 * ================================================================ */

typedef struct CondFrame {
    const char *file;
    int line;    /* %if 所在行 */
    bool parent; /* 外层是否活动 */
    bool active; /* 当前分支是否活动 */
    bool taken;  /* 是否已有分支命中 */
    bool seen_else;
} CondFrame;

typedef enum { CD_IF, CD_ELIF, CD_ELSE, CD_ENDIF } CondKind;

typedef enum {
    CA_EXPR,      /* 表达式 */
    CA_DEF,       /* 宏已定义 */
    CA_NDEF,      /* 宏未定义 */
    CA_IDN,       /* 记号序列相同 */
    CA_NIDN,      /* 记号序列不同 */
    CA_IDNI,      /* 记号序列相同（忽略大小写） */
    CA_NIDNI,     /* 记号序列不同（忽略大小写） */
    CA_NUM,       /* 单个数字字面量 */
    CA_NNUM,      /* 不是单个数字字面量 */
    CA_STR,       /* 单个字符串字面量 */
    CA_NSTR,      /* 不是单个字符串字面量 */
    CA_TOKEN,     /* 单个记号 */
    CA_NTOKEN,    /* 不是单个记号 */
    CA_EMPTY,     /* 空参数 */
    CA_NEMPTY,    /* 非空参数 */
    CA_CTX,       /* 当前上下文名相同 */
    CA_NCTX,      /* 当前上下文名不同（或无上下文） */
    CA_ENV,       /* 环境变量存在且非空 */
    CA_NENV,      /* 环境变量不存在或为空 */
    CA_MDEF,      /* 多行宏已定义 */
    CA_NMDEF,     /* 多行宏未定义 */
    CA_DEFALIAS,  /* 别名已定义（%ifdefalias） */
    CA_NDEFALIAS, /* 别名未定义 */
    CA_DIR,       /* 是 tatum 支持的指令/伪指令（%ifdirective） */
    CA_NDIR,      /* 不是（%ifndirective） */
    CA_FILE,      /* 引号串命名的文件可读（%iffile） */
    CA_NFILE,     /* 不可读（%ifnfile） */
    CA_USABLE,    /* 包存在于内嵌包表（%ifusable） */
    CA_NUSABLE,   /* 包不存在（%ifnusable） */
    CA_USING,     /* 包已由本 PP 实例加载（%ifusing） */
    CA_NUSING     /* 包未加载（%ifnusing） */
} CondArg;

/* ================================================================
 * 行处理与文件处理
 * ================================================================ */

/* 行源：文件或内存中的宏体/%rep 体。
 * 文件源有两条读入路径（ADR-0096）：ring == NULL 走原 fgets 按行路径；
 * 非 NULL 时 ring 是容量为 ring_cap 的环形缓冲，head/tail/used 描述
 * 有效区，两段都可能回绕到数组开头。状态按 Src 实例保存，%include
 * 递归时各源文件互不干扰。 */
typedef struct {
    FILE *fp; /* 非空表示文件源 */
    const char *path;
    int cur;    /* 已读物理行数 */
    SBuf buf;   /* 文件源复用缓冲（逻辑行内容） */
    char *ring; /* 环形读缓冲；NULL = 按行读入 */
    size_t ring_cap;
    size_t ring_head;
    size_t ring_tail;
    size_t ring_used;
    const char *const *lines; /* 内存源（宏体或内嵌宏包） */
    const int *line_nums;     /* 内存源逐行行号；NULL 表示统一使用 mem_line */
    const int *def_line_nums; /* 宏体定义处行号（只喂 __?LINE?__，不改诊断） */
    size_t nlines;
    size_t ip;
    int mem_line;          /* 内存源的默认行号（调用点） */
    int track_line_off;    /* 顶层内存源：像文件源一样应用 %line 偏移（ADR-0281） */
    const char *file;      /* 诊断文件名 */
    const LexRules *rules; /* 文件源多行记录组装所用的词法规则 */
    unsigned long long max_input_bytes;
    unsigned long long max_line_bytes;
    unsigned long long bytes_read;
    bool limit_failed;
} Src;

/* ================================================================
 * 预处理器函数（ADR-0077）
 *
 * 手册 5.5 的 26 个函数本质是**内建单行宏**：按实参展开为字符串，可用于
 * 任何会做单行宏展开的位置。因此实现落在 pp_expand() 的 TK_MREF 分支上，
 * 不需要碰表达式解析器。
 *
 * 实参切分复用 parse_args()（`{}` 剥离、顶层逗号、圆括号配平）——这正是
 * NASM 对函数实参的规则（手册 5.5.12）。
 *
 * 惰性口径按实测（ADR-0077 D3）：只有被选中的实参才展开；`%count` 例外，
 * 它连单行宏都不展开，只认 `%[...]` 间接引用。
 * ================================================================ */

typedef bool (*PpFn)(PP *pp, const char *file, TokVec *tv, size_t pos, size_t end, const Tok *call,
                     ArgList *args, int depth, TokVec *out);

struct PpFuncEntry {
    const char *name; /* 不含 '%'，大小写不敏感 */
    bool is_cond;     /* 取 CondArg 求值器 */
    CondArg cond;
    bool negate; /* 仅 is_cond && cond == CA_EXPR（%isn） */
    PpFn fn;     /* is_cond 为 false 时用 */
};

/* ---- preproc.c ---- */
void pp_set_output_format(PP *pp, const char *name);
void pp_set_pass(PP *pp, int pass);
void pp_set_pragmas(PP *pp, TatumPragmas *pragmas);
void pp_init(PP *pp, FILE *out);
void pp_destroy(PP *pp);
void pp_set_include_dirs(PP *pp, const char *const *dirs, int n);
bool pp_lex(const PP *pp, const char *file, int line, const char *text, bool quiet, TokVec *out);
bool exec_source(PP *pp, Src *src, bool in_macro_body, int depth);
bool pp_do_file(PP *pp, const char *path);
bool pp_process_file(PP *pp, const char *path);
bool pp_process_stream(PP *pp, FILE *fp, const char *name);
bool pp_define_cmdline(PP *pp, const char *def);
int tatum_run_file(const char *input, const char *output, const TatumOptions *opt);
int tatum_run_stream(FILE *input, const char *input_name, const char *output,
                     const TatumOptions *opt);

/* ---- preproc_expand.c ---- */
void args_free(ArgList *a);
void strvec_init(StrVec *sv);
void strvec_push(StrVec *sv, char *line, int line_no);
void strvec_free(StrVec *sv);
bool parse_args(PP *pp, const char *file, TokVec *tv, size_t lparen, bool empty_as_one,
                size_t *end_out, ArgList *out);
bool expand_str_op(PP *pp, const char *file, TokVec *tv, size_t *pi, int depth);
bool mref_is_ctx_name(const char *s);
long ctx_resolve(PP *pp, const char *file, const Tok *t, const char **bare);
bool pp_expand(PP *pp, const char *file, TokVec *tv, int depth);
void push_num_repl(TokVec *repl, const Tok *calltok, int64_t v);
bool all_digits_str(const char *s);
void pp_resolve_here(PP *pp, TokVec *tv);
const Macro *macro_resolve(const PP *pp, const char *name);
bool handle_mref_bracket(PP *pp, const char *file, TokVec *tv, size_t *pi, int depth);
bool tokvs_equal(const TokVec *a, const TokVec *b, bool icase);

/* ---- preproc_cond.c ---- */
bool pp_active(const PP *pp);
bool cond_lookup(const char *name, CondKind *kind, CondArg *arg);
void cond_check_base(PP *pp, size_t base);
size_t arg_end(const TokVec *tv);
bool cond_expr(PP *pp, const char *file, TokVec *tv, bool negate);
void tv_slice(const TokVec *src, size_t begin, size_t end, TokVec *dst);
bool cond_eval(PP *pp, const char *file, TokVec *tv, CondArg arg, const char *dir);
bool pp_cond_directive(PP *pp, const char *file, TokVec *tv);
void handle_exitrep(PP *pp, const char *file, TokVec *tv);

/* ---- preproc_macro.c ---- */
void handle_local(PP *pp, const char *file, TokVec *tv);
void handle_rotate(PP *pp, const char *file, TokVec *tv);
bool macro_exiting(const PP *pp);
void handle_exitmacro(PP *pp, const char *file, TokVec *tv);
void handle_push(PP *pp, const char *file, TokVec *tv);
void handle_pop(PP *pp, const char *file, TokVec *tv);
void handle_repl(PP *pp, const char *file, TokVec *tv);
void handle_stacksize(PP *pp, const char *file, TokVec *tv);
void handle_arg(PP *pp, const char *file, TokVec *tv);
void split_args(const TokVec *tv, size_t begin, size_t end, ArgList *out);
bool body_substitute(const MacroFrame *mf, const TokVec *in, const char *file, int line,
                     TokVec *out);
void invoke_multiline(PP *pp, const char *file, int line, TokVec *tv, const char *name, int depth);
void handle_macro_def(PP *pp, Src *src, const char *file, int line, TokVec *tv, bool icase,
                      bool recursive);
void handle_rep(PP *pp, Src *src, const char *file, int line, TokVec *tv, bool in_macro_body,
                int depth);
TraceFrame *active_macro_trace(PP *pp);
bool has_multi_macro(PP *pp, const char *name);
void tag_def_line(TokVec *tv, int def_line);

/* ---- preproc_directive.c ---- */
bool file_exists(const char *path);
/* 按 `%include` 的搜索顺序定位文件；找到返回 malloc 的路径。
 * MASM 的 `INCLUDE` 复用同一口径（ADR-0231 D3）。 */
char *pp_find_include(PP *pp, const char *cur_file, const char *name);
/* 带行标记写出一行（MASM 的「标签 + 宏调用」把标签先单独成行） */
void pp_emit_line(PP *pp, const char *file, int line, const char *text);
bool pp_directive_depth(PP *pp, const char *file, TokVec *tv, int depth);
bool pp_directive(PP *pp, const char *file, TokVec *tv);
bool strip_dnl(PP *pp, TokVec *tv);
void masm_rewrite(PP *pp, TokVec *tv);
void pp_track_location(PP *pp, const TokVec *tv);

/* ---- preproc_string.c ---- */
char *string_decode(const char *file, const Tok *t, size_t *len_out);
char *string_encode(const char *data, size_t len);
void stringize_tokens(const TokVec *tv, char prefix, SBuf *out);
void define_str_macro(PP *pp, const char *file, int line, const char *name, const char *data,
                      size_t len, bool icase);
void handle_defstr(PP *pp, const char *file, TokVec *tv, bool icase);
void handle_deftok(PP *pp, const char *file, TokVec *tv, bool icase);
void handle_strcat(PP *pp, const char *file, TokVec *tv);
void handle_strlen(PP *pp, const char *file, TokVec *tv);
void handle_substr(PP *pp, const char *file, TokVec *tv);

/* ---- preproc_func.c ---- */
void pf_fix_lead(TokVec *out, size_t from, const Tok *at);
void pf_fix_lead_empty(TokVec *tv, size_t pos, int sp_before);
const struct PpFuncEntry *ppfunc_lookup(const char *name);
bool ppfunc_expand(PP *pp, const char *file, TokVec *tv, size_t *pi, int depth);

/* ---- preproc_source.c ---- */
void src_init_file(Src *s, FILE *fp, const char *path, const LexRules *rules, int read_buffer);
void src_set_limits(Src *s, unsigned long long max_input_bytes, unsigned long long max_line_bytes);
void src_init_lines(Src *s, const char *const *lines, const int *line_nums, size_t n, int line,
                    const char *file);
void src_destroy(Src *s);
bool src_next(Src *s, int *line_no, char **out);

/* ---- preproc_render.c ---- */
void render_token(const Tok *t, char prefix, bool preserve, SBuf *out);
void tok_set_ws(Tok *t, const char *ws);
void tok_prepend_ws(Tok *t, const char *ws);
int tv_col(const TokVec *tv, size_t i);
void pp_render(const TokVec *tv, char prefix, SBuf *out);
void pp_render_preserve(const TokVec *tv, char prefix, SBuf *out);

/* ---- preproc_stdmac.c ---- */
Macro *pp_builtin_new(const char *name, MacroBuiltin which);
void pp_register_stdmacs(PP *pp);
const UsePkg *use_pkg_find(const char *name);
void pp_register_pkg_builtins(PP *pp);
void stdmac_expand(PP *pp, const char *file, const char *name, const Tok *at, TokVec *out);
bool pp_load_use_package(PP *pp, const UsePkg *pkg);

/* ---- preproc_dep.c ---- */
void dep_add(PP *pp, const char *path);
char *dep_default_target(const char *input);
void build_dep_rule(const PP *pp, const char *target, SBuf *out);

/* ---- preproc_masm.c（ADR-0231 D3，TC-328） ----
 * 文本层 MASM 预处理器。`masm_line()` 的返回值决定 exec_line 的走向：
 * HANDLED = 本行已被消费（宏定义/条件/重复块/包含/文本等价）；
 * PASS = 未消费，*subst 非 NULL 表示行文本已被形参代入，调用方应以它
 * 重新词法分析并继续通用路径。 */
typedef enum { MASM_PASS = 0, MASM_HANDLED = 1 } MasmResult;

void masm_free(PP *pp);
void masm_state_init(PP *pp);
bool masm_active(const PP *pp);
size_t masm_cond_depth(const PP *pp);
void masm_cond_check_base(PP *pp, size_t base);

/* ---- preproc.c -> pipeline.c orchestration boundary (TC-442) ---- */
typedef char *(*PreprocIncbinResolver)(const char *src_file, const char *name,
                                       const char *const *include_dirs, int n_include_dirs);

int preproc_run_stream_into(FILE *in, const char *input_name, const char *output, FILE *sink,
                            SBuf *sink_mem, const TatumOptions *opt, int pass,
                            TatumPragmas *pragmas, PreprocIncbinResolver incbin_resolver);
int preproc_run_mem_into(const char *src_text, const char *input_name, SBuf *sink_mem,
                         const TatumOptions *opt, int pass, TatumPragmas *pragmas);
bool masm_exiting(const PP *pp);
MasmResult masm_line(PP *pp, Src *src, const char *file, int line, const char *text, int depth,
                     char **subst);
/* 非活动区：只跟踪条件指令的嵌套，其余行丢弃 */
void masm_skip_line(PP *pp, const char *file, int line, const char *text);

extern const UsePkg USE_PKGS[TATUM_USE_PKG_COUNT];
extern const char *const PP_FLOATIZE_NAMES[];
extern const char *const PP_FLOAT_SPECIAL_NAMES[];
extern const char *const PP_ILOG2_NAMES[];
extern const struct PpLimit PP_LIMITS[3];
#endif /* TATUM_PREPROC_INTERNAL_H */
