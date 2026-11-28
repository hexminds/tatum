#include "preproc.h"

#include "compat.h"
#include "cli.h"
#include "diag.h"
#include "quote.h"
#include "expr.h"
#include "lang_run.h"
#include "outfile.h"
#include "nasm_use_pkgs.h"

#include <limits.h>
#include <time.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>

static void pp_diag_trace(void *user);

/* ================================================================
 * PP 生命周期
 * ================================================================ */

/* 创建预定义宏条目（MK_BUILTIN，展开时按当前位置求值） */
static Macro *pp_builtin_new(const char *name, MacroBuiltin which) {
    Macro *m = macro_new(name, MK_BUILTIN, false, 0);
    m->builtin = which;
    return m;
}

/* ---------------- 标准宏族 `__?…?__`（ADR-0080） ---------------- */

/* NASM 3.02 实际定义的 27 个名字（逐个 `%ifdef` 量过，ADR-0080 §2.1）。
 * 不列 `__?DEBUG_FORMAT?__` / `__?NASM_SNAPSHOT?__` / `__?ENDIAN?__`——
 * 3.02 自身也没定义，补上反而是另一种谎报。 */
static const char *const PP_STDMAC_NAMES[] = {
    "FILE", "LINE", "BITS", "PTR", "PASS", "OUTPUT_FORMAT", "SECT",
    "DEFAULT", "LIST_OPTIONS", "LIST_OPTIONS_DEFAULT", "NASM_LIMITS",
    "NASM_VER", "NASM_MAJOR", "NASM_MINOR", "NASM_SUBMINOR",
    "NASM_PATCHLEVEL", "NASM_VERSION_ID",
    "DATE", "DATE_NUM", "TIME", "TIME_NUM", "POSIX_TIME",
    "UTC_DATE", "UTC_DATE_NUM", "UTC_TIME", "UTC_TIME_NUM",
    "SECTALIGN_ALIGN_UPDATES_SECTION", NULL
};

static void pp_register_stdmacs(PP *pp) {
    for (size_t i = 0; PP_STDMAC_NAMES[i]; i++) {
        const char *n = PP_STDMAC_NAMES[i];
        SBuf full;
        sbuf_init(&full);
        sbuf_puts(&full, "__?");
        sbuf_puts(&full, n);
        sbuf_puts(&full, "?__");
        Macro *m = pp_builtin_new(full.data, BUILTIN_STDMAC);
        m->stdmac = n;
        (void)ms_put(pp->macros, m);
        sbuf_free(&full);
    }
}

/* ---------------- 标准宏包表 `__?…?__`（ADR-0081 D1） ---------------- */

typedef struct {
    const char    *name;
    const char *const *lines;
} UsePkg;

static const UsePkg USE_PKGS[TATUM_USE_PKG_COUNT] = {
    { "altreg",     TATUM_USEMAC_ALTREG     },
    { "smartalign", TATUM_USEMAC_SMARTALIGN },
    { "fp",         TATUM_USEMAC_FP         },
    { "ifunc",      TATUM_USEMAC_IFUNC      },
    { "masm",       TATUM_USEMAC_MASM       },
    { "vtern",      TATUM_USEMAC_VTERN      }
};

static bool pp_load_use_package(PP *pp, const UsePkg *pkg);
static const Macro *macro_resolve(const PP *pp, const char *name);

static const UsePkg *use_pkg_find(const char *name) {
    if (!name) {
        return NULL;
    }
    for (size_t i = 0; i < TATUM_USE_PKG_COUNT; i++) {
        if (strcasecmp(USE_PKGS[i].name, name) == 0) {
            return &USE_PKGS[i];
        }
    }
    return NULL;
}

/* 包依赖的 NASM 内建 token（ADR-0081 D4）。名字仍按标准宏的
 * `__?…?__` 拼写，大小写敏感；`stdmac` 存函数种类/特殊值种类。 */
static const char *const PP_FLOATIZE_NAMES[] = {
    "float8", "float16", "bfloat16", "float32", "float64",
    "float80m", "float80e", "float128l", "float128h", NULL
};
static const char *const PP_FLOAT_SPECIAL_NAMES[] = {
    "Infinity", "infinity", "NaN", "nan", "QNaN", "qnan", "SNaN", "snan", NULL
};
static const char *const PP_ILOG2_NAMES[] = {
    "ilog2e", "ilog2w", "ilog2f", "ilog2c", NULL
};

static void pp_register_pkg_builtins(PP *pp) {
    SBuf full;
    sbuf_init(&full);
#define REG_PKG_BUILTIN(name, which, npar, kind)                         \
    do {                                                                \
        full.len = 0;                                                   \
        if (full.data) { full.data[0] = '\0'; }                         \
        sbuf_puts(&full, "__?");                                        \
        sbuf_puts(&full, (name));                                       \
        sbuf_puts(&full, "?__");                                        \
        Macro *m = pp_builtin_new(full.data, (which));                   \
        m->nparams = (npar);                                            \
        m->stdmac = (kind);                                             \
        (void)ms_put(pp->macros, m);                                    \
    } while (0)

    for (size_t i = 0; PP_FLOATIZE_NAMES[i]; i++) {
        REG_PKG_BUILTIN(PP_FLOATIZE_NAMES[i], BUILTIN_FLOATIZE, 1,
                        PP_FLOATIZE_NAMES[i]);
    }
    for (size_t i = 0; PP_FLOAT_SPECIAL_NAMES[i]; i++) {
        REG_PKG_BUILTIN(PP_FLOAT_SPECIAL_NAMES[i], BUILTIN_FLOAT_SPECIAL, 0,
                        PP_FLOAT_SPECIAL_NAMES[i]);
    }
    for (size_t i = 0; PP_ILOG2_NAMES[i]; i++) {
        REG_PKG_BUILTIN(PP_ILOG2_NAMES[i], BUILTIN_ILOG2, 1,
                        PP_ILOG2_NAMES[i]);
    }
    REG_PKG_BUILTIN("masm_ptr", BUILTIN_MASM_PTR, 0, "masm_ptr");
    REG_PKG_BUILTIN("masm_flat", BUILTIN_MASM_FLAT, 0, "masm_flat");
#undef REG_PKG_BUILTIN
    sbuf_free(&full);
}

void pp_set_output_format(PP *pp, const char *name) {
    pp->ofmt = name && name[0] ? name : "bin";
}

void pp_set_pass(PP *pp, int pass) {
    pp->pass = pass;
}

void pp_set_pragmas(PP *pp, TatumPragmas *pragmas) {
    pp->pragmas = pragmas;
}

void pp_init(PP *pp, FILE *out) {
    pp->macros = ms_new();
    pp->mmacros = ms_new();
    pp->include_dirs = NULL;
    pp->n_include_dirs = 0;
    pp->prefix = '%';
    pp->n_comments = (int)lexer_default_comments(pp->comments);
    pp->comment_keep_priority = 0;
    pp->whitespace_preserve = 0;
    pp->empty_ws_drop = 0;
    pp->comment_nesting = 0;
    pp->max_depth = TATUM_DEFAULT_MAX_DEPTH;
    pp->max_include = TATUM_DEFAULT_MAX_INCLUDE;
    pp->max_rep = TATUM_DEFAULT_MAX_REP;
    pp->read_buffer = TATUM_DEFAULT_READ_BUFFER;
    pp->aliases_off = false;
    pp->sane_empty = false;
    pp->line_off = 0;
    pp->line_inc = 1;
    pp->line_file = NULL;
    pp->cur_path = NULL;
    pp->out = out;
    pp->include_depth = 0;
    pp->fatal = false;
    pp->line_changed = false;
    pp->exp_stack = NULL;
    pp->n_exp = 0;
    pp->cap_exp = 0;
    pp->conds = NULL;
    pp->n_cond = 0;
    pp->cap_cond = 0;
    pp->mframe = NULL;
    pp->rep = NULL;
    pp->trace = NULL;
    pp->macro_serial = 0;
    pp->line_markers = false;
    pp->have_last_marker = false;
    pp->last_marker_file = NULL;
    pp->last_marker_chain = NULL;
    pp->last_marker_defs = NULL;
    pp->last_marker_ats = NULL;
    pp->last_marker_line = 0;
    pp->listing = NULL;
    pp->src_line = 0;
    pp->src_file = NULL;
    pp->src_chain = NULL;
    /* 上下文栈（ADR-0079）：清零由下面统一做 */
    pp->list_cur_file = NULL;
    pp->ctx = NULL;
    pp->n_ctx = 0;
    pp->cap_ctx = 0;
    pp->ctx_serial = 0;
    /* 栈帧状态：默认模型与 NASM 一致（16 位栈、near 帧、参数从 +4 起）。
     * 单位字节，与 bits 无关（ADR-0079 D5）。 */
    pp->sf_stacksize = 2;
    pp->sf_argoff = 4;
    pp->sf_localoff = 0;
    pp->sf_ptr = "bp";
    pp->deps = NULL;
    pp->n_deps = 0;
    pp->cap_deps = 0;
    pp->cur_line = 0;
    pp->counter = 0;
    pp->bits = 16; /* NASM 的初始模式 */
    /* 标准宏族要报的构建期事实（ADR-0080 D5）：默认 bin / 只预处理 / .text。
     * 真正的值由前端用 pp_set_output_format()/pp_set_pass() 覆盖。 */
    pp->ofmt = "bin";
    pp->pass = 3;
    pp->sect = str_dup(".text");
    pp->pragmas = NULL;
    pp->loc = 0;
    memset(pp->use_loaded, 0, sizeof pp->use_loaded);
    pp->masm_loaded = false;
    pp->loading_package = false;
    /* 预定义宏（C 传统风格）：可 %undef 删除、可重定义（走重定义警告） */
    (void)ms_put(pp->macros, pp_builtin_new("__FILE__", BUILTIN_FILE));
    (void)ms_put(pp->macros, pp_builtin_new("__LINE__", BUILTIN_LINE));
    (void)ms_put(pp->macros, pp_builtin_new("__COUNTER__", BUILTIN_COUNTER));
    pp_register_stdmacs(pp);
    pp_register_pkg_builtins(pp);
    /* 宏体内诊断附带回溯链（PP 存活期间占用钩子） */
    diag_set_trace(pp_diag_trace, pp);
}

void pp_destroy(PP *pp) {
    diag_set_trace(NULL, NULL);
    ms_free(pp->macros);
    ms_free(pp->mmacros);
    pp->mmacros = NULL;
    free(pp->exp_stack);
    pp->exp_stack = NULL;
    pp->n_exp = 0;
    pp->cap_exp = 0;
    free(pp->conds);
    pp->conds = NULL;
    pp->n_cond = 0;
    pp->cap_cond = 0;
    free(pp->line_file);
    pp->line_file = NULL;
    free(pp->sect);
    pp->sect = NULL;
    pp->mframe = NULL;
    pp->rep = NULL;
    pp->trace = NULL;
    for (size_t i = 0; i < pp->n_ctx; i++) {
        ms_free(pp->ctx[i].locals);
        free(pp->ctx[i].name);
    }
    free(pp->ctx);
    pp->ctx = NULL;
    pp->n_ctx = 0;
    pp->cap_ctx = 0;
    for (size_t i = 0; i < pp->n_deps; i++) {
        free(pp->deps[i]);
    }
    free(pp->deps);
    pp->deps = NULL;
    pp->n_deps = 0;
    pp->cap_deps = 0;
    free(pp->last_marker_file);
    pp->last_marker_file = NULL;
    free(pp->last_marker_chain);
    pp->last_marker_chain = NULL;
    free(pp->last_marker_defs);
    pp->last_marker_defs = NULL;
    free(pp->last_marker_ats);
    pp->last_marker_ats = NULL;
    free(pp->src_file);
    pp->src_file = NULL;
    free(pp->src_chain);
    pp->src_chain = NULL;
    free(pp->list_cur_file);
    pp->list_cur_file = NULL;
}

void pp_set_include_dirs(PP *pp, const char *const *dirs, int n) {
    pp->include_dirs = dirs;
    pp->n_include_dirs = n;
}

/* 由 PP 的当前配置构造词法规则 */
static LexRules pp_rules(const PP *pp) {
    LexRules r;
    r.prefix = pp->prefix;
    r.comments = pp->comments;
    r.n_comments = pp->n_comments > 0 ? (size_t)pp->n_comments : 0;
    r.keep_priority = pp->comment_keep_priority != 0;
    r.block_nesting = pp->comment_nesting != 0;
    return r;
}

/* 对完整记录做词法分析；quiet 不产生诊断 */
static bool pp_lex(const PP *pp, const char *file, int line, const char *text,
                   bool quiet, TokVec *out) {
    LexRules r = pp_rules(pp);
    return lex_text(&r, file, line, text, quiet, out, NULL);
}

/* 记录一个依赖路径：按字符串去重，保持首次出现顺序 */
static void dep_add(PP *pp, const char *path) {
    for (size_t i = 0; i < pp->n_deps; i++) {
        if (strcmp(pp->deps[i], path) == 0) {
            return;
        }
    }
    if (pp->n_deps == pp->cap_deps) {
        size_t ncap = pp->cap_deps ? pp->cap_deps * 2 : 8;
        char **nd = (char **)realloc(pp->deps, ncap * sizeof(char *));
        if (!nd) {
            diag_oom();
        }
        pp->deps = nd;
        pp->cap_deps = ncap;
    }
    pp->deps[pp->n_deps++] = str_dup(path);
}

static bool exp_in_progress(const PP *pp, const Macro *m) {
    for (size_t i = 0; i < pp->n_exp; i++) {
        if (pp->exp_stack[i] == m) {
            return true;
        }
    }
    return false;
}

static void exp_push(PP *pp, const Macro *m) {
    if (pp->n_exp == pp->cap_exp) {
        size_t ncap = pp->cap_exp ? pp->cap_exp * 2 : 16;
        const Macro **ns =
            (const Macro **)realloc(pp->exp_stack, ncap * sizeof(Macro *));
        if (!ns) {
            diag_oom();
        }
        pp->exp_stack = ns;
        pp->cap_exp = ncap;
    }
    pp->exp_stack[pp->n_exp++] = m;
}

static void exp_pop(PP *pp) {
    if (pp->n_exp > 0) {
        pp->n_exp--;
    }
}

/* ================================================================
 * 渲染
 * ================================================================ */

static void render_token(const Tok *t, char prefix, bool preserve,
                         SBuf *out) {
    switch (t->kind) {
    case TK_MREF:
        sbuf_putc(out, prefix);
        sbuf_puts(out, t->text);
        break;
    case TK_LITPCT:
        /* "%%" 转义渲染为单个前缀字符；孤立 "%" 原样输出 */
        if (t->text[0] && t->text[1]) {
            sbuf_putc(out, prefix);
        } else {
            sbuf_puts(out, t->text);
        }
        break;
    case TK_PARAM: /* 展开后不应残留；防御性渲染 */
        sbuf_putc(out, prefix);
        sbuf_printf(out, "%d", t->index);
        break;
    case TK_COMMENT:
        /* 行注释：保则原样输出，弃则整段移除 */
        if (t->keep) {
            sbuf_puts(out, t->text);
        }
        break;
    case TK_BCOMMENT:
        if (t->keep) {
            sbuf_puts(out, t->text);
        } else {
            /* 不可保留的块注释：保留内部换行以维持输出行数一致；
             * 归一化模式下无内部换行时输出一个空格，避免两侧记号粘连；
             * 保留模式下原地移除，不额外插入空格 */
            int nl = 0;
            for (const char *s = t->text; *s; s++) {
                if (*s == '\n') {
                    nl++;
                }
            }
            if (nl == 0 && !preserve) {
                sbuf_putc(out, ' ');
            }
            for (int k = 0; k < nl; k++) {
                sbuf_putc(out, '\n');
            }
        }
        break;
    default:
        sbuf_puts(out, t->text);
        break;
    }
}

/* 用 ws 替换记号的前导空白文本（复制所有权） */
static void tok_set_ws(Tok *t, const char *ws) {
    char *dup = ws ? str_dup(ws) : NULL;
    free(t->ws);
    t->ws = dup;
}

/* 把 ws 拼到记号现有前导空白文本之前 */
static void tok_prepend_ws(Tok *t, const char *ws) {
    if (!ws || !*ws) {
        return;
    }
    if (!t->ws) {
        t->ws = str_dup(ws);
        return;
    }
    size_t a = strlen(ws);
    size_t b = strlen(t->ws);
    char *n = (char *)malloc(a + b + 1);
    if (!n) {
        diag_oom();
    }
    memcpy(n, ws, a);
    memcpy(n + a, t->ws, b + 1);
    free(t->ws);
    t->ws = n;
}

/* 取记号列号；越界或 tv 为空时返回 0（表示列号未知） */
static int tv_col(const TokVec *tv, size_t i) {
    return (tv && i < tv->n) ? tv->v[i].col : 0;
}

static void pp_render_mode(const TokVec *tv, char prefix, bool preserve,
                           SBuf *out) {
    for (size_t i = 0; i < tv->n; i++) {
        const Tok *t = &tv->v[i];
        if (t->kind == TK_COMMENT && !t->keep) {
            /* 被丢弃的行注释不留下前置空白（避免行尾空格） */
            continue;
        }
        if (i == 0) {
            /* 行首空白按首记号列号原样保留 */
            if (t->sp_before) {
                if (preserve && t->ws) {
                    sbuf_puts(out, t->ws);
                } else {
                    int n = preserve ? t->sp_count : t->col - 1;
                    if (n < 1) {
                        n = 1;
                    }
                    for (int k = 0; k < n; k++) {
                        sbuf_putc(out, ' ');
                    }
                }
            }
        } else if (t->sp_before) {
            if (preserve && t->ws) {
                sbuf_puts(out, t->ws);
            } else {
                int n = 1;
                if (preserve && t->sp_count > 0) {
                    n = t->sp_count;
                }
                for (int k = 0; k < n; k++) {
                    sbuf_putc(out, ' ');
                }
            }
        }
        render_token(t, prefix, preserve, out);
    }
}

void pp_render(const TokVec *tv, char prefix, SBuf *out) {
    pp_render_mode(tv, prefix, false, out);
}

void pp_render_preserve(const TokVec *tv, char prefix, SBuf *out) {
    pp_render_mode(tv, prefix, true, out);
}

/* ================================================================
 * 字符串工具（%defstr/%deftok/%strcat/%strlen/%substr/%str 共用）
 * ================================================================ */

/* 取出字符串字面量的内容（去掉两侧引号）。语义与数据上下文一致
 * （ADR-0069）：单/双引号不处理转义、反引号处理 NASM 全集；唯一实现在
 * src/quote.c。
 *
 * 解码失败时报 PP075 并返回 NULL——调用方必须中止当前指令，否则后续的
 * 长度/下标检查会派生第二条诊断（ADR-0039 D3）。 */
static char *string_decode(const char *file, const Tok *t, size_t *len_out) {
    const char    *s = t->text;
    size_t         n = strlen(s);
    unsigned char *tmp = NULL;
    size_t         got = 0;
    QuoteErr       qe = {QUOTE_OK, 0, 0};
    SBuf           b;

    *len_out = 0;
    if (n < 2) {
        return NULL; /* lexer 保证带两侧引号，走不到这里 */
    }
    tmp = (unsigned char *)malloc(n + 1);
    if (!tmp) {
        diag_oom();
        return NULL;
    }
    QuoteStatus st = quote_decode(s, n, tmp, n, &got, &qe);
    if (st != QUOTE_OK) {
        char        msg[96];
        const char *text = "invalid escape sequence in string argument";
        switch (st) {
        case QUOTE_ERR_ESCAPE_EOL:
            text = "unterminated escape sequence in string argument";
            break;
        case QUOTE_ERR_BAD_HEX:
            text = "invalid \\x escape in string argument";
            break;
        case QUOTE_ERR_BAD_UNICODE:
            text = "invalid \\u or \\U escape in string argument";
            break;
        case QUOTE_ERR_UNKNOWN_ESCAPE:
            snprintf(msg, sizeof msg,
                     "unknown escape sequence '\\%c' in string argument",
                     qe.esc);
            text = msg;
            break;
        default:
            break;
        }
        diag_error_c_at("PP075", file, t->line, t->col + (int)qe.off, text);
        free(tmp);
        return NULL;
    }
    sbuf_init(&b);
    sbuf_putn(&b, (const char *)tmp, got);
    free(tmp);
    *len_out = b.len;
    return sbuf_steal(&b);
}

/* 把字节序列编码为反引号字符串字面量。反引号串是唯一处理转义的引号
 * （ADR-0069），因此控制字符必须回写成转义序列——否则真换行会进到中间
 * 文本、把一条语句劈成两行。 */
static char *string_encode(const char *data, size_t len) {
    SBuf b;
    sbuf_init(&b);
    sbuf_putc(&b, '`');
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)data[i];
        switch (c) {
        case '\\':
            sbuf_putn(&b, "\\\\", 2);
            break;
        case '`':
            sbuf_putn(&b, "\\`", 2);
            break;
        case '\n':
            sbuf_putn(&b, "\\n", 2);
            break;
        case '\r':
            sbuf_putn(&b, "\\r", 2);
            break;
        case '\t':
            sbuf_putn(&b, "\\t", 2);
            break;
        default:
            if (c < 0x20 || c == 0x7F) {
                char hex[8];
                snprintf(hex, sizeof hex, "\\x%02X", c);
                sbuf_putn(&b, hex, strlen(hex));
            } else {
                sbuf_putc(&b, (char)c);
            }
            break;
        }
    }
    sbuf_putc(&b, '`');
    return sbuf_steal(&b);
}

/* 把记号序列渲染为字符串内容：行注释及其后内容丢弃，块注释按空白处理，
 * 记号间空白归一化为单个空格，首尾空白不保留。 */
static void stringize_tokens(const TokVec *tv, char prefix, SBuf *out) {
    bool first = true;
    bool pending_space = false;
    for (size_t i = 0; i < tv->n; i++) {
        const Tok *t = &tv->v[i];
        if (t->kind == TK_COMMENT) {
            break;
        }
        if (t->kind == TK_BCOMMENT) {
            pending_space = true;
            continue;
        }
        if (!first && (t->sp_before || pending_space)) {
            sbuf_putc(out, ' ');
        }
        render_token(t, prefix, false, out);
        first = false;
        pending_space = false;
    }
}

/* 定义展开为字符串常量的单行宏（无参、大小写敏感） */
static void define_str_macro(PP *pp, const char *file, int line,
                             const char *name, const char *data, size_t len,
                             bool icase) {
    (void)file; /* 重定义已改为静默（ADR-0040 D2），此函数不再报诊断 */
    Macro *m = macro_new(name, MK_LAZY, icase, 0);
    Tok t = {0};
    t.kind = TK_STRING;
    t.text = string_encode(data, len);
    t.line = line;
    t.col = 1;
    t.sp_before = 0;
    t.sp_count = 0;
    tv_push(&m->body, t);
    /* 单行宏重定义静默替换：与 NASM 一致（ADR-0040 D2）。 */
    ms_put(pp->macros, m);
}

/* ================================================================
 * 宏参数解析与代入
 * ================================================================ */

typedef struct {
    TokVec *v;
    size_t  n;
} ArgList;

static void args_free(ArgList *a) {
    for (size_t i = 0; i < a->n; i++) {
        tv_free(&a->v[i]);
    }
    free(a->v);
    a->v = NULL;
    a->n = 0;
}

/* 拥有所有权的字符串行集合（%macro/%rep 的宏体），并记录每行原始行号 */
typedef struct {
    char  **v;
    int    *ln;
    size_t  n, cap;
} StrVec;

static void strvec_init(StrVec *sv) {
    sv->v = NULL;
    sv->ln = NULL;
    sv->n = 0;
    sv->cap = 0;
}

static void strvec_push(StrVec *sv, char *line, int line_no) {
    if (sv->n == sv->cap) {
        size_t ncap = sv->cap ? sv->cap * 2 : 8;
        char **nv = (char **)realloc(sv->v, ncap * sizeof(char *));
        if (!nv) {
            diag_oom();
        }
        int *nl = (int *)realloc(sv->ln, ncap * sizeof(int));
        if (!nl) {
            diag_oom();
        }
        sv->v = nv;
        sv->ln = nl;
        sv->cap = ncap;
    }
    sv->v[sv->n] = line;
    sv->ln[sv->n] = line_no;
    sv->n++;
}

static void strvec_free(StrVec *sv) {
    for (size_t i = 0; i < sv->n; i++) {
        free(sv->v[i]);
    }
    free(sv->v);
    free(sv->ln);
    sv->v = NULL;
    sv->ln = NULL;
    sv->n = 0;
    sv->cap = 0;
}

/* %rep 执行上下文：%exitrep 置位后立即结束所属循环 */
typedef struct RepFrame {
    struct RepFrame *prev;
    bool exit;
} RepFrame;

/* 多行宏执行上下文：参数可被 %rotate 重排 */
typedef struct MacroFrame {
    struct MacroFrame *prev;
    StrVec  body;      /* 宏体行副本（避免定义在执行期间被重定义/删除） */
    ArgList args;      /* 补齐到 max_params 的实参列表（供 %N 与 %rotate） */
    char   *name;      /* 存储键副本（递归检测与诊断） */
    char   *declared;  /* 声明拼写副本（%??） */
    char   *invoked;   /* 调用拼写副本（%?） */
    char   *def_file_copy; /* 定义处文件名的帧内副本（防止宏重定义后悬空） */
    int     nargs;     /* 形参个数上限（max_params） */
    int     actual_nargs; /* 补齐后的实参个数（%0 与 %{A:B} 的端点口径） */
    int     min_params;   /* 本次调用命中的定义范围（重载/递归检测） */
    int     max_params;
    unsigned long id;  /* %% 局部标签序号 */
    bool    exit;      /* %exitmacro 置位后立即结束本次宏展开 */
    char  **locals;    /* %local 声明的局部标识符（strdup 拥有） */
    size_t  n_locals, cap_locals;
    const char *file;
    int     line;
} MacroFrame;

typedef struct TraceFrame {
    struct TraceFrame *prev;
    const char *name;  /* 宏名；%rep 帧不使用 */
    const char *file;
    int line;
    int col;
    const char *def_file; /* 多行宏：定义时生效的报告文件名；否则 NULL */
    int def_off;          /* 多行宏：定义时的 %line 偏移，不随调用点变化 */
    int def_line;         /* 多行宏：当前宏体行的报告行号，逐行刷新 */
    int iteration;     /* > 0 表示多轮帧（当前迭代序号） */
    int iter_total;    /* 多轮帧的总轮数；0 = 未知（ADR-0106 D2） */
    bool single;       /* true：单行宏展开；false：多行宏调用 */
} TraceFrame;

/* ADR-0098：定义处附注按 NASM 的「外层→内层」顺序输出，而帧链是
 * inner→outer，所以递归到链尾再往回发。只有多行宏帧带定义坐标。 */
static void pp_defs_trace_rev(const TraceFrame *f) {
    if (!f) {
        return;
    }
    pp_defs_trace_rev(f->prev);
    if (!f->single && f->iteration <= 0 && f->def_file && f->def_line > 0) {
        diag_note_c_at("PP105", f->def_file, f->def_line, 0,
                       "from macro '%s' defined here", f->name);
    }
}

/* 诊断回溯钩子：宏展开/执行体中发生错误/警告时，由内向外逐帧输出
 * 调用链。多行宏、单行宏展开与 %rep 迭代都建立帧。 */
static void pp_diag_trace(void *user) {
    PP *pp = (PP *)user;
    for (const TraceFrame *f = pp->trace; f; f = f->prev) {
        if (f->iteration > 0) {
            diag_note_c_at("PP074", f->file, f->line, f->col,
                           "in %%rep body (iteration %d) from here",
                           f->iteration);
        } else if (f->single) {
            diag_note_c_at("PP073", f->file, f->line, f->col,
                           "in macro '%s' expanded from here", f->name);
        } else {
            diag_note_c_at("PP073", f->file, f->line, f->col,
                           "in macro '%s' invoked from here", f->name);
        }
    }
    pp_defs_trace_rev(pp->trace);
}

/* 从 tv[lparen]（"(" 记号）解析实参列表。
 * 逗号在顶层（圆括号深度 1 且不在花括号内）切分；
 * 花括号用于分组，自身被剥离。
 * 成功时 *end_out 置为闭括号之后的位置。 */
static bool parse_args(PP *pp, const char *file, TokVec *tv, size_t lparen,
                       bool empty_as_one, size_t *end_out, ArgList *out) {
    (void)pp;
    out->v = NULL;
    out->n = 0;
    size_t cap = 0;
    TokVec cur;
    tv_init(&cur);
    bool have_any = false; /* 括号内是否有任何内容 */

    int depth = 1;
    int brace = 0;
    size_t j = lparen + 1;
    for (; j < tv->n; j++) {
        Tok *t = &tv->v[j];
        if (t->kind == TK_PUNCT && strcmp(t->text, "(") == 0) {
            depth++;
            tv_push(&cur, tok_clone(t));
            have_any = true;
            continue;
        }
        if (t->kind == TK_PUNCT && strcmp(t->text, ")") == 0) {
            depth--;
            if (depth == 0) {
                break;
            }
            tv_push(&cur, tok_clone(t));
            have_any = true;
            continue;
        }
        if (t->kind == TK_PUNCT && strcmp(t->text, "{") == 0) {
            brace++;
            have_any = true;
            continue; /* 花括号剥离 */
        }
        if (t->kind == TK_PUNCT && strcmp(t->text, "}") == 0 && brace > 0) {
            brace--;
            have_any = true;
            continue; /* 花括号剥离 */
        }
        if (t->kind == TK_PUNCT && strcmp(t->text, ",") == 0 &&
            depth == 1 && brace == 0) {
            /* 顶层逗号：切分 */
            if (out->n == cap) {
                size_t ncap = cap ? cap * 2 : 4;
                TokVec *nv = (TokVec *)realloc(out->v, ncap * sizeof(TokVec));
                if (!nv) {
                    diag_oom();
                }
                out->v = nv;
                cap = ncap;
            }
            out->v[out->n++] = cur;
            tv_init(&cur);
            have_any = true;
            continue;
        }
        tv_push(&cur, tok_clone(t));
        have_any = true;
    }

    if (depth != 0) {
        diag_error_c_at("PP034", file, tv->v[lparen].line, tv_col(tv, lparen),
                        "unterminated macro argument list");
        tv_free(&cur);
        args_free(out);
        return false;
    }

    /* "()" 一般是 0 个参数；但单行宏调用 `f()`（f 有形参）在 NASM 里是
     * **一个空实参**（`%define h(a) 1%,a` + `h()` 得 1，实测 3.02）。
     * 只有 `%define f()` 这种零参函数式宏才把 `()` 当 0 个。 */
    if (!have_any && empty_as_one) {
        have_any = true;
    }
    if (have_any) {
        if (out->n == cap) {
            size_t ncap = cap ? cap * 2 : 4;
            TokVec *nv = (TokVec *)realloc(out->v, ncap * sizeof(TokVec));
            if (!nv) {
                diag_oom();
            }
            out->v = nv;
            cap = ncap;
        }
        out->v[out->n++] = cur;
    } else {
        tv_free(&cur);
    }
    *end_out = j + 1;
    return true;
}

/* 将形参代入宏体：%0 → 实参计数，%k → 第 k 个实参的记号克隆 */
/* %?/%??/%*?/%*??：宏自名。`%?`/`%*?` 取调用拼写，`%??`/`%*??` 取声明
 * 拼写（NASM 5.3.3）。单行宏与多行宏共用这套口径。 */
static bool self_name_ref(const Tok *t) {
    return t->kind == TK_MREF &&
           (strcmp(t->text, "?") == 0 || strcmp(t->text, "??") == 0 ||
            strcmp(t->text, "*?") == 0 || strcmp(t->text, "*??") == 0);
}

static void push_ident_at(TokVec *out, const char *text, const Tok *pos,
                          int line) {
    Tok c = {0};
    c.kind = TK_IDENT;
    c.text = str_dup(text);
    c.line = line;
    c.col = pos->col;
    c.sp_before = pos->sp_before;
    c.sp_count = pos->sp_count;
    c.ws = pos->ws ? str_dup(pos->ws) : NULL;
    tv_push(out, c);
}

/* `%?`/`%??` 产生的自名不能再被当作宏调用：`vtern` 包就靠它调用
 * 与宏同名的真实指令（NASM 的记号带「不展开」标记）。 */
static void push_ident_noexpand(TokVec *out, const char *text, const Tok *pos,
                                int line) {
    push_ident_at(out, text, pos, line);
    out->v[out->n - 1].no_expand = true;
}

/* `%limit` 的极限名表（ADR-0077 D8）。`__?NASM_LIMITS?__` 与 `%limit()`
 * 共用这一份（ADR-0080 D4）——两处各抄一份迟早对不上。 */
/* %limit(name[, which])：键名沿用 tatum `--max-*` 口径，未知键 → 0 */
struct PpLimit {
    const char *name;
    int64_t (*cur)(const PP *pp);
    int64_t def;
};

static int64_t pf_lim_rep(const PP *pp) { return pp->max_rep; }
static int64_t pf_lim_depth(const PP *pp) { return pp->max_depth; }
static int64_t pf_lim_include(const PP *pp) { return pp->max_include; }

static const struct PpLimit PP_LIMITS[] = {
    {"rep", pf_lim_rep, TATUM_DEFAULT_MAX_REP},
    {"macro-levels", pf_lim_depth, TATUM_DEFAULT_MAX_DEPTH},
    {"include", pf_lim_include, TATUM_DEFAULT_MAX_INCLUDE},
};

/* ---------------- 标准宏族 `__?…?__` 的展开（ADR-0080 D1/D2） ---------- */

/* 生成一条展开产物记号。sp_before 显式给出：多记号宏的第一个继承调用点
 * 的前导空白，其余自带间距（否则 `[section .text]` 会渲染成三个空格）。 */
static void push_num_repl(TokVec *repl, const Tok *calltok, int64_t v);

static void push_std_tok(TokVec *out, TokKind kind, const char *text,
                         const Tok *at, int sp_before) {
    Tok t = {0};
    t.kind = kind;
    t.text = str_dup(text);
    t.line = at->line;
    t.col = at->col;
    t.sp_before = sp_before;
    t.sp_count = sp_before;
    tv_push(out, t);
}

static void push_std_str(TokVec *out, const char *s, char quote,
                         const Tok *at) {
    SBuf b;
    sbuf_init(&b);
    sbuf_putc(&b, quote);
    sbuf_puts(&b, s);
    sbuf_putc(&b, quote);
    push_std_tok(out, TK_STRING, b.data, at, at->sp_before);
    sbuf_free(&b);
}

/* 取本地时间或 UTC（`__?DATE?__` 族）。拿不到时退化为 1970-01-01。 */
static void stdmac_now(int utc, struct tm *out) {
    time_t     t = time(NULL);
    struct tm *p = utc ? gmtime(&t) : localtime(&t);
    if (p) {
        *out = *p;
    } else {
        memset(out, 0, sizeof *out);
        out->tm_year = 70;
        out->tm_mday = 1;
    }
}

static void stdmac_expand(PP *pp, const char *file, const char *name,
                          const Tok *at, TokVec *out) {
    struct tm tm;
    char      buf[64];

    if (strcmp(name, "FILE") == 0) {
        /* NASM 给的是单引号串；tatum 统一走 string_encode（反引号），
         * `db` 出来的字节相同，`%defstr` 的文本不同（ADR-0080 §4）。 */
        Tok t = {0};
        t.kind = TK_STRING;
        t.text = string_encode(file, strlen(file));
        t.line = at->line;
        t.col = at->col;
        t.sp_before = at->sp_before;
        t.sp_count = at->sp_count;
        t.ws = at->ws ? str_dup(at->ws) : NULL;
        tv_push(out, t);
        return;
    }
    if (strcmp(name, "LINE") == 0) {
        /* 记号自带的行号：宏体里的 `__?LINE?__` 报**定义处**行（实测），
         * 与 `__LINE__` 的调用点语义是两回事（ADR-0080 D2）。 */
        push_num_repl(out, at, at->def_line ? at->def_line : at->line);
        return;
    }
    if (strcmp(name, "BITS") == 0) {
        push_num_repl(out, at, pp->bits);
        return;
    }
    if (strcmp(name, "PTR") == 0) {
        push_std_tok(out, TK_IDENT,
                     pp->bits >= 64 ? "qword"
                                    : (pp->bits >= 32 ? "dword" : "word"),
                     at, at->sp_before);
        return;
    }
    if (strcmp(name, "PASS") == 0) {
        push_num_repl(out, at, pp->pass);
        return;
    }
    if (strcmp(name, "OUTPUT_FORMAT") == 0) {
        /* 裸标识符，不是引号串——实测 `db __?OUTPUT_FORMAT?__` 报
         * `symbol 'bin' not defined`。 */
        push_std_tok(out, TK_IDENT, pp->ofmt ? pp->ofmt : "bin", at,
                     at->sp_before);
        return;
    }
    if (strcmp(name, "SECT") == 0) {
        SBuf b;
        sbuf_init(&b);
        sbuf_puts(&b, "[section ");
        sbuf_puts(&b, pp->sect && pp->sect[0] ? pp->sect : ".text");
        sbuf_putc(&b, ']');
        TokVec sub;
        tv_init(&sub);
        if (lex_line_quiet(file, at->line, b.data, pp->prefix, ';', &sub)) {
            for (size_t k = 0; k < sub.n; k++) {
                Tok c = tok_clone(&sub.v[k]);
                c.line = at->line;
                free(c.ws);
                c.ws = NULL;
                c.sp_before = k == 0 ? at->sp_before : (k == 2 ? 1 : 0);
                c.sp_count = c.sp_before;
                tv_push(out, c);
            }
        }
        tv_free(&sub);
        sbuf_free(&b);
        return;
    }
    if (strcmp(name, "DEFAULT") == 0) {
        /* tatum 不支持 `[default]`，恒报默认状态（ADR-0080 §4）。 */
        static const struct {
            const char *text;
            int         space;
        } toks[] = {
            { "abs", 0 },  { ",", 0 }, { "fs", 0 }, { ":", 0 }, { "abs", 0 },
            { ",", 0 },    { "gs", 0 }, { ":", 0 }, { "abs", 0 }, { ",", 0 },
            { "nobnd", 0 },
        };
        for (size_t k = 0; k < sizeof toks / sizeof toks[0]; k++) {
            const char *w = toks[k].text;
            bool punct = w[0] == ',' || w[0] == ':';
            push_std_tok(out, punct ? TK_PUNCT : TK_IDENT, w, at,
                         k == 0 ? at->sp_before : toks[k].space);
        }
        return;
    }
    if (strcmp(name, "LIST_OPTIONS") == 0 ||
        strcmp(name, "LIST_OPTIONS_DEFAULT") == 0) {
        /* tatum 没有 `-l` 子选项，永远是空串（NASM 无选项时同为 `''`）。 */
        push_std_str(out, "", '\'', at);
        return;
    }
    if (strcmp(name, "NASM_LIMITS") == 0) {
        /* 报 tatum 自己的极限名，与 `%limit` 同源（ADR-0080 D4）。 */
        for (size_t k = 0; k < sizeof PP_LIMITS / sizeof PP_LIMITS[0]; k++) {
            if (k) {
                push_std_tok(out, TK_PUNCT, ",", at, 0);
            }
            push_std_str(out, PP_LIMITS[k].name, '\'', at);
        }
        return;
    }
    if (strcmp(name, "NASM_VER") == 0) {
        /* 方言兼容级别，不是 tatum 自身版本（ADR-0080 D3）。 */
        push_std_str(out, "3.02", '"', at);
        return;
    }
    if (strcmp(name, "NASM_MAJOR") == 0) {
        push_num_repl(out, at, 3);
        return;
    }
    if (strcmp(name, "NASM_MINOR") == 0) {
        push_num_repl(out, at, 2);
        return;
    }
    if (strcmp(name, "NASM_SUBMINOR") == 0) {
        push_num_repl(out, at, 0);
        return;
    }
    if (strcmp(name, "NASM_PATCHLEVEL") == 0) {
        push_num_repl(out, at, 0);
        return;
    }
    if (strcmp(name, "NASM_VERSION_ID") == 0) {
        push_num_repl(out, at, 0x03020000LL);
        return;
    }
    if (strcmp(name, "SECTALIGN_ALIGN_UPDATES_SECTION") == 0) {
        /* tatum 的 `align` 不顺带 `sectalign`（ADR-0080 §4），所以答 0。 */
        push_num_repl(out, at, 0);
        return;
    }
    if (strcmp(name, "DATE") == 0 || strcmp(name, "UTC_DATE") == 0) {
        stdmac_now(name[0] == 'U', &tm);
        strftime(buf, sizeof buf, "%Y-%m-%d", &tm);
        push_std_str(out, buf, '"', at);
        return;
    }
    if (strcmp(name, "DATE_NUM") == 0 || strcmp(name, "UTC_DATE_NUM") == 0) {
        stdmac_now(name[0] == 'U', &tm);
        strftime(buf, sizeof buf, "%Y%m%d", &tm);
        push_num_repl(out, at, strtoll(buf, NULL, 10));
        return;
    }
    if (strcmp(name, "TIME") == 0 || strcmp(name, "UTC_TIME") == 0) {
        stdmac_now(name[0] == 'U', &tm);
        strftime(buf, sizeof buf, "%H:%M:%S", &tm);
        push_std_str(out, buf, '"', at);
        return;
    }
    if (strcmp(name, "TIME_NUM") == 0 || strcmp(name, "UTC_TIME_NUM") == 0) {
        /* `HHMMSS`，不是秒数——实测 17:12:38 → 171238（ADR-0080 §2.1）。 */
        stdmac_now(name[0] == 'U', &tm);
        push_num_repl(out, at,
                      (int64_t)tm.tm_hour * 10000 + (int64_t)tm.tm_min * 100 +
                          tm.tm_sec);
        return;
    }
    if (strcmp(name, "POSIX_TIME") == 0) {
        push_num_repl(out, at, (int64_t)time(NULL));
        return;
    }
    /* 表里没有的名字走不到这里；真到了就当未定义，原样保留调用。 */
    push_std_tok(out, TK_IDENT, at->text, at, at->sp_before);
}

/* 形参声明修饰符（ADR-0077 D9 补）：`&` = 代入前展开再转引号字符串，
 * `&&` = 已经是字符串时不重复加引号，`!` = 不剥空白与花括号（tatum 的实参
 * 收集本来就剥离，见 ADR-0077 的偏离说明）。 */
#define PM_AMP 1u
#define PM_AMP2 2u
#define PM_BANG 4u
#define PM_GREEDY 8u /* `a+`：最后一个形参吸收剩余实参（ADR-0077 D9 补） */

static void substitute_args(PP *pp, const Macro *m, const ArgList *args,
                            const Tok *calltok, TokVec *out) {
    tv_init(out);
    for (size_t i = 0; i < m->body.n; i++) {
        const Tok *bt = &m->body.v[i];
        if (self_name_ref(bt)) {
            const char *nm = strstr(bt->text, "??") ? m->decl_name
                                                    : calltok->text;
            push_ident_noexpand(out, nm, bt, calltok->line);
            continue;
        }
        if (bt->kind == TK_MREF && strcmp(bt->text, ",") == 0) {
            /* `%,`：紧随其后的形参展开非空时补一个逗号（NASM 5.3.3） */
            bool emit = true;
            const Tok *nx = (i + 1 < m->body.n) ? &m->body.v[i + 1] : NULL;
            if (nx && nx->kind == TK_PARAM) {
                if (nx->index == 0) {
                    emit = args->n > 0;
                } else if ((size_t)nx->index <= args->n) {
                    emit = args->v[nx->index - 1].n > 0;
                }
            }
            if (emit) {
                Tok c = {0};
                c.kind = TK_PUNCT;
                c.text = str_dup(",");
                c.line = calltok->line;
                c.col = bt->col;
                c.sp_before = bt->sp_before;
                c.sp_count = bt->sp_count;
                c.ws = bt->ws ? str_dup(bt->ws) : NULL;
                tv_push(out, c);
            }
            continue;
        }
        if (bt->kind == TK_PARAM) {
            if (bt->index == 0) {
                Tok t = {0};
                t.kind = TK_NUMBER;
                char buf[24];
                snprintf(buf, sizeof buf, "%llu",
                         (unsigned long long)args->n);
                t.text = str_dup(buf);
                t.line = calltok->line;
                t.col = bt->col;
                t.sp_before = bt->sp_before;
                t.sp_count = bt->sp_count;
                t.ws = bt->ws ? str_dup(bt->ws) : NULL;
                t.index = 0;
                tv_push(out, t);
            } else {
                const TokVec *a = &args->v[bt->index - 1];
                unsigned char mod =
                    (m->param_mod && bt->index - 1 < m->nparams)
                        ? m->param_mod[bt->index - 1]
                        : 0;
                bool already_str = a->n == 1 && a->v[0].kind == TK_STRING;
                if ((mod & PM_AMP) && !((mod & PM_AMP2) && already_str)) {
                    /* `&x`：展开后转引号字符串（已是字符串则再引一次） */
                    SBuf sb;
                    sbuf_init(&sb);
                    stringize_tokens(a, pp->prefix, &sb);
                    Tok st = {0};
                    st.kind = TK_STRING;
                    st.text = string_encode(sb.data ? sb.data : "", sb.len);
                    st.line = calltok->line;
                    st.col = bt->col;
                    st.sp_before = bt->sp_before;
                    st.sp_count = bt->sp_count;
                    st.ws = bt->ws ? str_dup(bt->ws) : NULL;
                    tv_push(out, st);
                    sbuf_free(&sb);
                    continue;
                }
                for (size_t k = 0; k < a->n; k++) {
                    Tok c = tok_clone(&a->v[k]);
                    if (k == 0) {
                        c.sp_before = bt->sp_before;
                        c.sp_count = bt->sp_count;
                        c.col = bt->col;
                        tok_set_ws(&c, bt->ws);
                    }
                    tv_push(out, c);
                }
            }
        } else {
            Tok c = tok_clone(bt);
            c.line = calltok->line; /* 诊断定位到调用处 */
            tv_push(out, c);
        }
    }
}

/* ================================================================
 * 展开引擎
 * ================================================================ */

static bool expand_macro_at(PP *pp, const char *file, TokVec *tv, size_t pos,
                            const Macro *m, int depth, size_t *next_i);

/* `%[...]` 宏间接引用（定义放在 tv_slice 之后） */
static bool handle_mref_bracket(PP *pp, const char *file, TokVec *tv,
                                size_t *pi, int depth);

/* 处理 tv[i] 处的 %+ 拼接：合并左右记号文本、重新词法分析并展开，
 * 替换 [i-1, i+2) 区间。边缘的 %+ 静默丢弃。 */
static bool handle_concat(PP *pp, const char *file, TokVec *tv,
                          size_t *pi, int depth) {
    size_t i = *pi;
    if (i == 0 || i + 1 >= tv->n) {
        tv_remove(tv, i, 1);
        pp->line_changed = true;
        /* i 不前进（当前位置已是下一记号） */
        return true;
    }

    SBuf merged;
    sbuf_init(&merged);
    render_token(&tv->v[i - 1], pp->prefix, false, &merged);
    render_token(&tv->v[i + 1], pp->prefix, false, &merged);
    char *text = sbuf_steal(&merged);

    int line = tv->v[i].line;
    int col = tv->v[i - 1].col;
    int sp = tv->v[i - 1].sp_before;
    int spc = tv->v[i - 1].sp_count;

    TokVec mt;
    bool ok = pp_lex(pp, file, line, text, false, &mt);
    free(text);
    if (!ok) {
        return false;
    }
    if (mt.n > 0) {
        mt.v[0].sp_before = sp;
        mt.v[0].sp_count = spc;
        mt.v[0].col = col;
        tok_set_ws(&mt.v[0], tv->v[i - 1].ws);
    }
    if (!pp_expand(pp, file, &mt, depth + 1)) {
        tv_free(&mt);
        return false;
    }

    tv_remove(tv, i - 1, 3);
    tv_insert(tv, i - 1, &mt);
    pp->line_changed = true;
    *pi = i - 1; /* 从合并结果处重扫 */
    return true;
}

/* %str(tokens)：括号内记号先展开，再字符串化为字符串常量。
 * 非紧邻 "(" 时按普通行内 %name 透传。 */
static bool expand_str_op(PP *pp, const char *file, TokVec *tv, size_t *pi,
                          int depth) {
    size_t i = *pi;
    if (i + 1 >= tv->n) {
        (*pi)++;
        return true;
    }
    const Tok *lp = &tv->v[i + 1];
    if (lp->kind != TK_PUNCT || strcmp(lp->text, "(") != 0 || lp->sp_before) {
        (*pi)++;
        return true;
    }

    int d = 1;
    size_t j = i + 2;
    for (; j < tv->n; j++) {
        const Tok *t = &tv->v[j];
        if (t->kind != TK_PUNCT) {
            continue;
        }
        if (strcmp(t->text, "(") == 0) {
            d++;
        } else if (strcmp(t->text, ")") == 0) {
            d--;
            if (d == 0) {
                break;
            }
        }
    }
    if (j >= tv->n) {
        diag_error_c_at("PP035", file, tv->v[i].line, tv_col(tv, i),
                        "unterminated %%str argument list");
        return false;
    }

    TokVec inner;
    tv_init(&inner);
    for (size_t k = i + 2; k < j; k++) {
        tv_push(&inner, tok_clone(&tv->v[k]));
    }
    if (!pp_expand(pp, file, &inner, depth + 1)) {
        tv_free(&inner);
        return false;
    }

    SBuf content;
    sbuf_init(&content);
    stringize_tokens(&inner, pp->prefix, &content);
    tv_free(&inner);

    Tok st = {0};
    st.kind = TK_STRING;
    st.text = string_encode(content.data ? content.data : "", content.len);
    st.line = tv->v[i].line;
    st.col = tv->v[i].col;
    st.sp_before = tv->v[i].sp_before;
    st.sp_count = tv->v[i].sp_count;
    st.ws = tv->v[i].ws ? str_dup(tv->v[i].ws) : NULL;
    sbuf_free(&content);

    TokVec repl;
    tv_init(&repl);
    tv_push(&repl, st);
    tv_remove(tv, i, j + 1 - i);
    tv_insert(tv, i, &repl);
    pp->line_changed = true;
    *pi = i;
    return true;
}

/* 预处理器函数（ADR-0077）：分派表查名与展开，定义在文件后段 */
static const struct PpFuncEntry *ppfunc_lookup(const char *name);
static bool ppfunc_expand(PP *pp, const char *file, TokVec *tv, size_t *pi,
                          int depth);
static void pf_fix_lead(TokVec *out, size_t from, const Tok *at);
static void pf_fix_lead_empty(TokVec *tv, size_t pos, int sp_before);

/* ---------------- 上下文局部名 `%$name` / `%$$name`（ADR-0079） ------------- */

/* 记号是否为「`%` + 若干净美元 + 名字」形态。只有 `$` 没有名字
 * （`%$`、`%$$`）时是字面输出，不算上下文名。 */
static bool mref_is_ctx_name(const char *s) {
    size_t k = 0;
    while (s[k] == '$') {
        k++;
    }
    return k > 0 && s[k] != '\0';
}

/* 解析上下文名：k 个 `$` = 从栈顶往下数第 k 层。
 * 返回目标下标；出错返回 -1（已报码）。*bare 给出不含 `$` 的名字。 */
static long ctx_resolve(PP *pp, const char *file, const Tok *t,
                        const char **bare) {
    const char *s = t->text;
    size_t k = 0;
    while (s[k] == '$') {
        k++;
    }
    *bare = s + k;
    if (pp->n_ctx == 0) {
        diag_error_c_at("PP090", file, t->line, t->col,
                        "'%%%s': context stack is empty", s);
        return -1;
    }
    if (k > pp->n_ctx) {
        diag_error_c_at("PP091", file, t->line, t->col,
                        "'%s': context stack is only %zu level%s deep",
                        *bare, pp->n_ctx, pp->n_ctx == 1 ? "" : "s");
        return -1;
    }
    return (long)pp->n_ctx - (long)k;
}

/* 命中本上下文的局部宏就展开，否则降级成标识符 `..@<序号>.<名字>`。 */
static bool ctx_name_expand(PP *pp, const char *file, TokVec *tv, size_t *pi,
                            int depth) {
    Tok *t = &tv->v[*pi];
    const char *bare = NULL;
    long idx = ctx_resolve(pp, file, t, &bare);
    if (idx < 0) {
        (*pi)++; /* 已报错：记号原样保留，与本实现「报错即丢弃该行」一致 */
        return true;
    }
    PPCtx *c = &pp->ctx[idx];
    const Macro *m = ms_find(c->locals, bare);
    if (m && !exp_in_progress(pp, m)) {
        size_t next = *pi;
        if (!expand_macro_at(pp, file, tv, *pi, m, depth, &next)) {
            return false;
        }
        *pi = next;
        return true;
    }
    size_t blen = strlen(bare) + 32;
    char *full = (char *)malloc(blen);
    if (!full) {
        diag_oom();
    }
    snprintf(full, blen, "..@%lu.%s", c->number, bare);
    free(t->text);
    t->text = full;
    t->kind = TK_IDENT;
    pp->line_changed = true; /* 否则字节级恒等快速路径会写回原文 */
    return true;
}

bool pp_expand(PP *pp, const char *file, TokVec *tv, int depth) {
    if (depth >= pp->max_depth) {
        diag_error_c_at("PP033", file, tv->n > 0 ? tv->v[0].line : 0, tv_col(tv, 0),
                        "macro expansion depth exceeds %d (recursive macro?)",
                        pp->max_depth);
        return false;
    }

    size_t i = 0;
    while (i < tv->n) {
        Tok *t = &tv->v[i];

        /* `%!NAME`：把环境变量的值当记号插入（手册 5.14.2）。词法上是
         * 孤立 `%` + `!` + 名字三个记号。TC-113 顺带落地：不实现的话
         * `%strlen(%!X)` 会静默把 `%!X` 当文本数长度（比报错更糟）。 */
        if (t->kind == TK_LITPCT && strcmp(t->text, "%") == 0 &&
            i + 2 < tv->n && tv->v[i + 1].kind == TK_PUNCT &&
            strcmp(tv->v[i + 1].text, "!") == 0 && !tv->v[i + 1].sp_before &&
            (tv->v[i + 2].kind == TK_IDENT || tv->v[i + 2].kind == TK_MREF ||
             tv->v[i + 2].kind == TK_STRING)) {
            /* 变量名含非标识符字符时写成引号串（手册 5.7.13 指向 5.14.2；
             * 实测 `%!"A.B"` 与 `%!'A.B'` 都被当名字解析。手册与实测都**没有**
             * `%!{...}` 花括号形态——3.02 把它原样输出后在表达式层报错。 */
            char  *namebuf = NULL;
            const char *vname = tv->v[i + 2].text;
            if (tv->v[i + 2].kind == TK_STRING) {
                size_t nlen = 0;
                namebuf = string_decode(file, &tv->v[i + 2], &nlen);
                if (!namebuf) {
                    return false;
                }
                vname = namebuf;
            }
            const char *val = getenv(vname);
            TokVec repl;
            tv_init(&repl);
            if (val) {
                if (val[0] && !pp_lex(pp, file, t->line, val, true, &repl)) {
                    tv_free(&repl);
                    free(namebuf);
                    return false;
                }
            } else {
                diag_warn_c_at("PP085", file, t->line, t->col,
                               "nonexistent environment variable '%s'", vname);
            }
            free(namebuf);
            namebuf = NULL;
            if (!pp_expand(pp, file, &repl, depth + 1)) {
                tv_free(&repl);
                return false;
            }
            size_t nrepl = repl.n;
            int lead = t->sp_before;
            if (nrepl > 0) {
                pf_fix_lead(&repl, 0, t);
            }
            tv_remove(tv, i, 3);
            tv_insert(tv, i, &repl);
            if (nrepl == 0) {
                pf_fix_lead_empty(tv, i, lead);
            }
            pp->line_changed = true;
            i += nrepl;
            continue;
        }

        if (t->kind == TK_LITPCT && strcmp(t->text, "%") == 0 &&
            i + 1 < tv->n && tv->v[i + 1].kind == TK_PUNCT &&
            strcmp(tv->v[i + 1].text, "[") == 0 && !tv->v[i + 1].sp_before) {
            if (!handle_mref_bracket(pp, file, tv, &i, depth)) {
                return false;
            }
            continue;
        }

        if (t->kind == TK_LITPCT) {
            /* "%%" 转义需重渲染为单个 %，标记行已修改 */
            if (t->text[0] && t->text[1]) {
                pp->line_changed = true;
            }
            i++;
            continue;
        }

        if (t->kind == TK_CONCAT) {
            if (!handle_concat(pp, file, tv, &i, depth)) {
                return false;
            }
            continue;
        }

        if (t->kind == TK_MREF) {
            if (mref_is_ctx_name(t->text)) {
                if (!ctx_name_expand(pp, file, tv, &i, depth)) {
                    return false;
                }
                continue;
            }
            if (!ppfunc_expand(pp, file, tv, &i, depth)) {
                return false;
            }
            continue;
        }

        if (t->kind == TK_IDENT) {
            if (t->no_expand) {
                i++;
                continue;
            }
            const Macro *m = ms_find(pp->macros, t->text);
            if (!m) {
                m = ms_find_icase(pp->macros, t->text);
            }
            if (!m || exp_in_progress(pp, m)) {
                i++;
                continue;
            }
            if (!expand_macro_at(pp, file, tv, i, m, depth, &i)) {
                return false;
            }
            continue;
        }

        i++;
    }
    return true;
}

/* 生成 MK_NUM 宏的数值替换记号 */
static void push_num_repl(TokVec *repl, const Tok *calltok, int64_t v) {
    Tok t = {0};
    t.kind = TK_NUMBER;
    char buf[24];
    snprintf(buf, sizeof buf, "%lld", (long long)v);
    t.text = str_dup(buf);
    t.line = calltok->line;
    t.col = calltok->col;
    t.sp_before = calltok->sp_before;
    t.sp_count = calltok->sp_count;
    t.ws = calltok->ws ? str_dup(calltok->ws) : NULL;
    tv_push(repl, t);
}

/* ---------------- 宏包内建 token 的值计算（ADR-0081 D5/D6） ---------------- */

typedef struct {
    int      sign;     /* 0/1 */
    int      raw_exp;  /* double 的 11 位指数 */
    uint64_t frac;     /* double 的 52 位尾数 */
    int      special;  /* 0 = 有限；1 = Inf；2 = QNaN；3 = SNaN */
} F64Parts;

static F64Parts f64_parts(double d) {
    F64Parts p = {0};
    uint64_t bits = 0;
    memcpy(&bits, &d, sizeof bits);
    p.sign = (int)(bits >> 63);
    p.raw_exp = (int)((bits >> 52) & 0x7ff);
    p.frac = bits & ((1ULL << 52) - 1);
    if (p.raw_exp == 0x7ff) {
        p.special = p.frac ? 2 : 1;
    }
    return p;
}

/* 从 double 的 (sign, raw_exp, frac) 打包成 IEEE binary interchange 格式。
 * eb/mb 是指数位与尾数位；mb <= 52，舍入为 round-to-nearest-even。 */
static uint64_t pack_ieee(const F64Parts *p, int eb, int mb) {
    uint64_t expmax = (1ULL << eb) - 1;
    uint64_t mantmask = (mb == 64) ? ~(uint64_t)0 : ((1ULL << mb) - 1);
    uint64_t signbit = (uint64_t)p->sign << (eb + mb);
    int special = p->special;

    if (special) {
        uint64_t mant = special == 2 ? (1ULL << (mb - 1))
                                     : (special == 3 ? 1ULL : 0);
        return signbit | (expmax << mb) | mant;
    }
    if (p->raw_exp == 0 && p->frac == 0) {
        return signbit;
    }

    uint64_t sig;
    int e;
    if (p->raw_exp) {
        sig = (1ULL << 52) | p->frac;
        e = p->raw_exp - 1023;
    } else {
        sig = p->frac;
        e = -1022;
        while (sig && !(sig & (1ULL << 52))) {
            sig <<= 1;
            e--;
        }
    }

    int shift = 52 - mb;
    uint64_t keep = shift ? sig >> shift : sig;
    if (shift > 0) {
        uint64_t rem = sig & ((1ULL << shift) - 1);
        uint64_t half = 1ULL << (shift - 1);
        if (rem > half || (rem == half && (keep & 1))) {
            keep++;
        }
    }
    if (keep == (1ULL << (mb + 1))) {
        keep >>= 1;
        e++;
    }

    int bias = (1 << (eb - 1)) - 1;
    int biased = e + bias;
    if (biased >= (int)expmax) {
        return signbit | (expmax << mb);
    }
    uint64_t mant;
    if (biased > 0) {
        mant = keep & mantmask;
    } else {
        int sh = 1 - biased;
        mant = sh >= 64 ? 0 : keep >> sh;
        if (sh > 0 && sh < 64) {
            uint64_t rem = keep & ((1ULL << sh) - 1);
            uint64_t half = 1ULL << (sh - 1);
            if (rem > half || (rem == half && (mant & 1))) {
                mant++;
            }
        }
        if (mant == (1ULL << mb)) {
            biased = 1;
            mant = 0;
        } else {
            biased = 0;
        }
    }
    return signbit | ((uint64_t)biased << mb) | (mant & mantmask);
}

/* 80/128 位格式只能给出低或高 8 字节（NASM 的 floatize 也只取 8 字节）。
 * 源精度以 double 为上限，见 ADR-0081 D5 的已知偏离。 */
static uint64_t pack_ext(const F64Parts *p, const char *fmt) {
    bool high = strcmp(fmt, "float80e") == 0 || strcmp(fmt, "float128h") == 0;
    bool is80 = strncmp(fmt, "float80", 7) == 0;
    uint64_t signbit = (uint64_t)p->sign << 63;

    if (p->special) {
        if (is80) {
            if (high) {
                return signbit | 0x7fffULL;
            }
            if (p->special == 2) {
                return 0xc000000000000000ULL;
            }
            if (p->special == 3) {
                return 0x8000000000000001ULL;
            }
            return 0x8000000000000000ULL; /* Inf 的显式整数位 */
        }
        if (high) {
            uint64_t v = signbit | (0x7fffULL << 48);
            if (p->special == 2) {
                v |= 1ULL << 47;
            }
            return v;
        }
        return p->special == 3 ? 1ULL : 0;
    }

    uint64_t sig = 0;
    int e = 0;
    if (p->raw_exp) {
        sig = (1ULL << 52) | p->frac;
        e = p->raw_exp - 1023;
    } else if (p->frac) {
        sig = p->frac;
        e = -1022;
        while (sig && !(sig & (1ULL << 52))) {
            sig <<= 1;
            e--;
        }
    }
    int biased = e + 16383;
    if (is80) {
        return high ? (signbit | (uint64_t)biased)
                    : (sig ? sig << 11 : 0);
    }
    uint64_t low = sig << 59;
    if (!high) {
        return low;
    }
    return signbit | ((uint64_t)biased << 48) | ((sig >> 5) & 0xffffffffffffULL);
}

/* 参数记号渲染成紧凑文本；只接受 NASM 的浮点字面量或特殊值标记。 */
static bool builtin_float_value(PP *pp, const char *file, const Macro *m,
                                const ArgList *args, int64_t *out) {
    TokVec text;
    tv_clone(&text, &args->v[0]);
    SBuf sb;
    sbuf_init(&sb);
    pp_render(&text, 0, &sb);
    tv_free(&text);
    char *raw = str_trim_dup(sb.data ? sb.data : "");
    sbuf_free(&sb);

    bool neg = false;
    const char *p = raw;
    if (*p == '+' || *p == '-') {
        neg = (*p == '-');
        p++;
    }
    F64Parts parts = {0};
    if (strcasecmp(p, "__?Infinity?__") == 0 ||
        strcasecmp(p, "__?infinity?__") == 0) {
        parts.special = 1;
        parts.sign = neg;
    } else if (strcasecmp(p, "__?QNaN?__") == 0 ||
               strcasecmp(p, "__?qnan?__") == 0 ||
               strcasecmp(p, "__?NaN?__") == 0 ||
               strcasecmp(p, "__?nan?__") == 0) {
        parts.special = 2;
        parts.sign = neg;
    } else if (strcasecmp(p, "__?SNaN?__") == 0 ||
               strcasecmp(p, "__?snan?__") == 0) {
        parts.special = 3;
        parts.sign = neg;
    } else {
        char *end = NULL;
        double d = strtod(raw, &end);
        if (end == raw || *end != '\0') {
            free(raw);
            diag_error_c("PP101", file, 0,
                         "floatize argument is not a floating-point constant");
            return false;
        }
        parts = f64_parts(d);
    }
    free(raw);

    const char *fmt = m->stdmac ? m->stdmac : "float32";
    uint64_t v;
    if (strncmp(fmt, "float80", 7) == 0 || strncmp(fmt, "float128", 8) == 0) {
        v = pack_ext(&parts, fmt);
    } else if (strcmp(fmt, "float8") == 0) {
        v = pack_ieee(&parts, 4, 3);
    } else if (strcmp(fmt, "float16") == 0) {
        v = pack_ieee(&parts, 5, 10);
    } else if (strcmp(fmt, "bfloat16") == 0) {
        v = pack_ieee(&parts, 8, 7);
    } else if (strcmp(fmt, "float32") == 0) {
        v = pack_ieee(&parts, 8, 23);
    } else {
        v = pack_ieee(&parts, 11, 52);
    }
    *out = (int64_t)v;
    (void)pp;
    return true;
}

static bool power_of_two(uint64_t v) {
    return v && !(v & (v - 1));
}

static int floor_log2(uint64_t v) {
    int n = -1;
    while (v) {
        v >>= 1;
        n++;
    }
    return n < 0 ? 0 : n;
}

static bool builtin_ilog2_value(const char *file, const Tok *call,
                                const Macro *m, const ArgList *args,
                                int64_t *out) {
    const char *fmt = m->stdmac ? m->stdmac : "ilog2e";
    int64_t input = 0;
    if (!expr_eval(&args->v[0], 0, args->v[0].n, &input, file)) {
        return false;
    }
    uint64_t v = (uint64_t)input;
    bool exact = power_of_two(v);
    if (!exact) {
        if (strcmp(fmt, "ilog2e") == 0) {
            diag_error_c_at("PP102", file, call->line, call->col,
                            "ilog2 argument is not a power of two");
            return false;
        }
        if (strcmp(fmt, "ilog2w") == 0) {
            diag_warn_c_at("PP103", file, call->line, call->col,
                           "ilog2 argument is not a power of two");
        }
    }
    if (strcmp(fmt, "ilog2c") == 0) {
        *out = v < 2 ? 0 : floor_log2(v - 1) + 1;
    } else {
        *out = floor_log2(v);
    }
    return true;
}

/* 带参内建：在实参预展开之后转成专用值，不走通用宏体代入。 */
static bool builtin_fn_value(PP *pp, const char *file, const Macro *m,
                             const ArgList *args, const Tok *call,
                             int64_t *out) {
    if (m->builtin == BUILTIN_FLOATIZE) {
        return builtin_float_value(pp, file, m, args, out);
    }
    if (m->builtin == BUILTIN_ILOG2) {
        return builtin_ilog2_value(file, call, m, args, out);
    }
    return false;
}

/* 展开 tv[pos] 处的宏调用。成功时 *next_i 为重扫描位置。 */
static bool expand_macro_at(PP *pp, const char *file, TokVec *tv, size_t pos,
                            const Macro *m, int depth, size_t *next_i) {
    const Tok *calltok = &tv->v[pos];
    size_t end = pos + 1; /* 调用占用的记号区间 [pos, end) */
    TokVec repl;
    tv_init(&repl);

    /* %defalias：别名本身没有宏体，改按 target 的**当前**定义展开。
     * `%aliases off` 或目标未定义时按未定义处理（原样留在输出里）。 */
    if (m->kind == MK_ALIAS) {
        if (pp->aliases_off || exp_in_progress(pp, m)) {
            *next_i = pos + 1;
            return true;
        }
        const Macro *tgt = ms_find(pp->macros, m->target);
        if (!tgt) {
            tgt = ms_find_icase(pp->macros, m->target);
        }
        if (!tgt || tgt == m) {
            *next_i = pos + 1;
            return true;
        }
        exp_push(pp, m); /* 别名成环（a→b→a）时到这里就断 */
        bool ok_alias = expand_macro_at(pp, file, tv, pos, tgt, depth, next_i);
        exp_pop(pp);
        return ok_alias;
    }

    /* 函数式形态：有参宏，或定义时写了空参数列表的 %define NAME() */
    bool fn_form = m->nparams > 0 || m->paren_decl;

    if (!fn_form) {
        if (m->kind == MK_BUILTIN) {
            /* __FILE__/__LINE__/__COUNTER__：按当前展开位置生成记号 */
            if (m->builtin == BUILTIN_LINE) {
                push_num_repl(&repl, calltok, pp->cur_line);
            } else if (m->builtin == BUILTIN_COUNTER) {
                push_num_repl(&repl, calltok, pp->counter++);
            } else if (m->builtin == BUILTIN_STDMAC) {
                /* `__?…?__` 标准宏族（ADR-0080 D1） */
                stdmac_expand(pp, file, m->stdmac ? m->stdmac : "", calltok,
                              &repl);
            } else if (m->builtin == BUILTIN_FLOAT_SPECIAL ||
                       m->builtin == BUILTIN_MASM_PTR ||
                       m->builtin == BUILTIN_MASM_FLAT) {
                /* 不透明标记：只给 floatize / MASM 记号改写识别。
                 * 同名记号再遇自身时 exp_in_progress() 会挡住递归。 */
                const char *mark = calltok->text;
                if (m->builtin == BUILTIN_MASM_PTR) {
                    mark = "__tatum_masm_ptr__";
                } else if (m->builtin == BUILTIN_MASM_FLAT) {
                    mark = "__tatum_masm_flat__";
                }
                push_ident_at(&repl, mark, calltok, calltok->line);
            } else {
                Tok t = {0};
                t.kind = TK_STRING;
                t.text = string_encode(file, strlen(file));
                t.line = calltok->line;
                t.col = calltok->col;
                t.sp_before = calltok->sp_before;
                t.sp_count = calltok->sp_count;
                t.ws = calltok->ws ? str_dup(calltok->ws) : NULL;
                tv_push(&repl, t);
            }
        } else if (m->kind == MK_NUM) {
            push_num_repl(&repl, calltok, m->value);
        } else {
            /* 逐记号克隆而不是 tv_clone：无参宏体里也可能有 `%?` 族，
             * 它们的取值只有到调用点才知道（调用拼写 vs 声明拼写）。
             * 普通记号保留**宏体定义处**的行号——回溯链的「in macro 'X'
             * expanded from here」用的就是它（见 test_directives 的嵌套用例）。 */
            for (size_t k = 0; k < m->body.n; k++) {
                const Tok *bt = &m->body.v[k];
                if (self_name_ref(bt)) {
                    const char *nm =
                        strstr(bt->text, "??") ? m->decl_name : calltok->text;
                    push_ident_noexpand(&repl, nm, bt, calltok->line);
                } else {
                    tv_push(&repl, tok_clone(bt));
                }
            }
        }
    } else {
        /* 要求紧邻无空格的 "("，否则按字面量保留 */
        if (pos + 1 >= tv->n || tv->v[pos + 1].kind != TK_PUNCT ||
            strcmp(tv->v[pos + 1].text, "(") != 0 ||
            tv->v[pos + 1].sp_before) {
            *next_i = pos + 1;
            return true;
        }
        ArgList args;
        if (!parse_args(pp, file, tv, pos + 1, m->nparams > 0, &end, &args)) {
            return false;
        }
        if (m->nparams > 0 && m->param_mod &&
            (m->param_mod[m->nparams - 1] & PM_GREEDY) &&
            args.n >= (size_t)m->nparams) {
            /* 贪婪形参：末位形参吸收剩余实参，逗号连接（实测
             * `%define H(a+) a` 调 `H(4,5,6)` 得 `4,5,6`） */
            size_t g = (size_t)m->nparams - 1;
            TokVec merged;
            tv_init(&merged);
            for (size_t k = g; k < args.n; k++) {
                if (k > g) {
                    Tok cm = {0};
                    cm.kind = TK_PUNCT;
                    cm.text = str_dup(",");
                    cm.line = calltok->line;
                    cm.col = calltok->col;
                    tv_push(&merged, cm);
                }
                for (size_t j = 0; j < args.v[k].n; j++) {
                    tv_push(&merged, tok_clone(&args.v[k].v[j]));
                }
                tv_free(&args.v[k]);
            }
            args.v[g] = merged;
            args.n = (size_t)m->nparams;
        }
        if (args.n != (size_t)m->nparams) {
            diag_error_c_at("PP029", file, calltok->line, calltok->col,
                            "macro '%s' expects %d argument(s), got %lu",
                            m->name, m->nparams, (unsigned long)args.n);
            args_free(&args);
            return false;
        }
        /* m4 式实参预展开（此时本宏尚未压栈，允许实参递归调用本宏） */
        for (size_t k = 0; k < args.n; k++) {
            if (!pp_expand(pp, file, &args.v[k], depth + 1)) {
                args_free(&args);
                return false;
            }
        }
        if (m->kind == MK_BUILTIN &&
            (m->builtin == BUILTIN_FLOATIZE || m->builtin == BUILTIN_ILOG2)) {
            int64_t val = 0;
            bool ok = builtin_fn_value(pp, file, m, &args, calltok, &val);
            if (ok) {
                push_num_repl(&repl, calltok, val);
            }
            args_free(&args);
            if (!ok) {
                return false;
            }
        } else if (m->kind == MK_NUM) {
            push_num_repl(&repl, calltok, m->value);
            args_free(&args);
        } else {
            substitute_args(pp, m, &args, calltok, &repl);
            args_free(&args);
        }
    }

    /* 行首空白/列号继承 */
    if (repl.n > 0) {
        repl.v[0].sp_before = calltok->sp_before;
        repl.v[0].sp_count = calltok->sp_count;
        repl.v[0].col = calltok->col;
        tok_set_ws(&repl.v[0], calltok->ws);
    }

    /* 防自递归：展开替换体期间本宏保持压栈 */
    exp_push(pp, m);
    TraceFrame tf;
    tf.prev = pp->trace;
    tf.name = m->name;
    tf.file = file;
    tf.line = calltok->line;
    tf.col = calltok->col;
    tf.def_file = NULL;  /* 单行宏不附注（NASM 3.02 实测） */
    tf.def_off = 0;
    tf.def_line = 0;
    tf.iteration = 0;
    tf.iter_total = 0;
    tf.single = true;
    pp->trace = &tf;
    bool ok = pp_expand(pp, file, &repl, depth + 1);
    pp->trace = tf.prev;
    exp_pop(pp);
    if (!ok) {
        tv_free(&repl);
        return false;
    }

    size_t repl_n = repl.n;
    /* 调用点前的空白先保存：tv_remove 后 calltok 指向的记号已改变 */
    int call_sp = calltok->sp_count;
    int call_sb = calltok->sp_before;
    char *call_ws = (repl_n == 0 && calltok->ws) ? str_dup(calltok->ws) : NULL;
    tv_remove(tv, pos, end - pos);
    tv_insert(tv, pos, &repl);
    if (repl_n == 0 && pos < tv->n && call_sb) {
        if (pp->empty_ws_drop && tv->v[pos].sp_before) {
            /* 空替换：前后均有空白时删除后继空白，只保留前导空白 */
            tv->v[pos].sp_before = 1;
            tv->v[pos].sp_count = call_sp > 0 ? call_sp : 1;
            tok_set_ws(&tv->v[pos], call_ws);
        } else {
            /* 空替换：调用点前的空白并入下一个记号，保留原有间距 */
            tv->v[pos].sp_before = 1;
            tv->v[pos].sp_count += call_sp;
            tok_prepend_ws(&tv->v[pos], call_ws);
        }
    }
    free(call_ws);
    pp->line_changed = true;

    /* 特例：替换体尾记号是有参宏且调用点紧随其后无空格 "(" 时，
     * 从替换起点重扫（覆盖 `%define f g` + `f(1)` 的别名场景）；
     * 否则跳过已完全展开的替换区间。 */
    if (repl_n > 0) {
        const Tok *tail = &tv->v[pos + repl_n - 1];
        if (tail->kind == TK_IDENT && pos + repl_n < tv->n) {
            const Macro *tm = ms_find(pp->macros, tail->text);
            if (!tm) {
                tm = ms_find_icase(pp->macros, tail->text);
            }
            const Tok *lp = &tv->v[pos + repl_n];
            if (tm && (tm->nparams > 0 || tm->paren_decl) &&
                !exp_in_progress(pp, tm) &&
                lp->kind == TK_PUNCT && strcmp(lp->text, "(") == 0 &&
                !lp->sp_before) {
                *next_i = pos;
                return true;
            }
        }
    }
    *next_i = pos + repl_n;
    return true;
}

/* ================================================================
 * 指令处理
 * ================================================================ */

static bool all_digits_str(const char *s) {
    if (!*s) {
        return false;
    }
    for (; *s; s++) {
        if (*s < '0' || *s > '9') {
            return false;
        }
    }
    return true;
}

/* `$` / `$$` 只在 smartalign 的 `%assign` 里需要（ADR-0081 D7）。
 * 不把求值器改成依赖 PP：直接把这两个记号替换成当前记账位置。 */
static void pp_resolve_here(PP *pp, TokVec *tv) {
    for (size_t i = 0; i < tv->n; i++) {
        const Tok *t = &tv->v[i];
        if ((t->kind != TK_IDENT && t->kind != TK_PUNCT) ||
            (strcmp(t->text, "$") != 0 && strcmp(t->text, "$$") != 0)) {
            continue;
        }
        /* 词法器把 `$` / `$$` 都收成 TK_IDENT，且 `$$` 是单个记号；
         * `$` 是当前记账位置，`$$` 是节起点（bin 平面模型里恒为 0）。 */
        bool dbl = strcmp(t->text, "$$") == 0;
        Tok rep = {0};
        rep.kind = TK_NUMBER;
        char buf[24];
        snprintf(buf, sizeof buf, "%lld",
                 (long long)(dbl ? 0 : pp->loc));
        rep.text = str_dup(buf);
        rep.line = t->line;
        rep.col = t->col;
        rep.sp_before = t->sp_before;
        rep.sp_count = t->sp_count;
        rep.ws = t->ws ? str_dup(t->ws) : NULL;
        tv_remove(tv, i, 1);
        TokVec one;
        tv_init(&one);
        tv_push(&one, rep);
        tv_insert(tv, i, &one);
    }
}

/* 处理 %define 全家桶（define/xdefine/idefine/ixdefine/assign/iassign） */
/* 名字记号的解析结果（ADR-0079 D2）：普通标识符落在全局 `pp->macros`，
 * `%$name` / `%$$name` 落在目标上下文的局部命名空间（大小写敏感）。
 * 返回 1 = 全局，2 = 上下文局部，0 = 形态不合法（调用方报码），
 * -1 = 上下文解析已报错。 */
static int name_target(PP *pp, const char *file, const Tok *t,
                       MacroStore **store, const char **bare) {
    if (t->kind == TK_IDENT) {
        *store = pp->macros;
        *bare = t->text;
        return 1;
    }
    if (t->kind == TK_MREF && mref_is_ctx_name(t->text)) {
        long idx = ctx_resolve(pp, file, t, bare);
        if (idx < 0) {
            return -1;
        }
        *store = pp->ctx[idx].locals;
        return 2;
    }
    return 0;
}

static void handle_define(PP *pp, const char *file, TokVec *tv,
                          MacroKind kind, bool icase, int depth) {
    /* 注释对语义透明：定义行中的行/块注释均不参与形参与宏体解析 */
    tv_strip_comments(tv);
    const char *dname = tv->v[0].text;
    int line = tv->v[0].line;

    MacroStore *store = NULL;
    const char *name = NULL;
    int nk = tv->n < 2 ? 0 : name_target(pp, file, &tv->v[1], &store, &name);
    if (nk <= 0) {
        if (nk == 0) {
            diag_error_c("PP008", file, line, "%%%s requires a macro name",
                         dname);
        }
        return;
    }

    /* 紧邻无空格的参数列表：记录形参名，供宏体中的裸标识符引用。
     * 名字借用 tv 的存储，在本函数结束前有效。 */
    int nparams = 0;
    int paren_decl = 0;
    size_t bi = 2;
    const char **pnames = NULL;
    unsigned char *pmods = NULL;
    unsigned char cur_mod = 0;
    size_t cap_names = 0;
    if (bi < tv->n && tv->v[bi].kind == TK_PUNCT &&
        strcmp(tv->v[bi].text, "(") == 0 && !tv->v[bi].sp_before) {
        paren_decl = 1;
        bi++;
        bool expect_name = true;
        for (;; bi++) {
            if (bi >= tv->n || tv->v[bi].kind == TK_COMMENT) {
                diag_error_c("PP016", file, line,
                             "unterminated parameter list in %%%s", dname);
                free(pnames);
                free(pmods);
                return;
            }
            Tok *t = &tv->v[bi];
            if (t->kind == TK_PUNCT && strcmp(t->text, ")") == 0) {
                if (expect_name && nparams > 0) {
                    diag_error_c("PP017", file, line,
                                 "expected parameter name in %%%s", dname);
                    free(pnames);
                    return;
                }
                bi++;
                break;
            }
            if (!expect_name) {
                if (t->kind == TK_PUNCT && strcmp(t->text, ",") == 0) {
                    expect_name = true;
                    continue;
                }
                /* `a+`：最后一个形参贪婪（手册 5.3.1） */
                if (t->kind == TK_PUNCT && strcmp(t->text, "+") == 0 &&
                    nparams > 0) {
                    pmods[nparams - 1] |= PM_GREEDY;
                    continue;
                }
                diag_error_c("PP018", file, line,
                             "expected ',' or ')' in parameter list");
                free(pnames);
                free(pmods);
                return;
            }
            if (t->kind != TK_IDENT) {
                /* 形参声明可带 `&`/`&&`/`!` 修饰符（手册 5.3.1；%map 的
                 * 例子就写 `%define alpha(&x) x`）。记录在 pmods 上，
                 * 代入时由 substitute_args() 处理。 */
                if (t->kind == TK_PUNCT &&
                    (strcmp(t->text, "&") == 0 ||
                     strcmp(t->text, "&&") == 0 ||
                     strcmp(t->text, "!") == 0)) {
                    if (t->text[0] == '!') {
                        cur_mod |= PM_BANG;
                    } else if (strcmp(t->text, "&&") == 0) {
                        cur_mod |= PM_AMP | PM_AMP2;
                    } else if (cur_mod & PM_AMP) {
                        cur_mod |= PM_AMP2; /* 两个 `&` 记号 = `&&` */
                    } else {
                        cur_mod |= PM_AMP;
                    }
                    continue;
                }
                diag_error_c("PP017", file, line,
                             "expected parameter name in %%%s", dname);
                free(pnames);
                free(pmods);
                return;
            }
            for (int k = 0; k < nparams; k++) {
                if (strcmp(pnames[k], t->text) == 0) {
                    diag_error_c("PP019", file, line,
                                 "duplicate parameter name '%s' in macro '%s'",
                                 t->text, name);
                    free(pnames);
                    return;
                }
            }
            if ((size_t)nparams == cap_names) {
                size_t ncap = cap_names ? cap_names * 2 : 4;
                const char **np =
                    (const char **)realloc(pnames, ncap * sizeof *np);
                if (!np) {
                    free(pnames);
                    diag_oom();
                }
                pnames = np;
                unsigned char *nmod = (unsigned char *)realloc(
                    pmods, ncap * sizeof *pmods);
                if (!nmod) {
                    free(pnames);
                    free(pmods);
                    diag_oom();
                }
                pmods = nmod;
                cap_names = ncap;
            }
            pnames[nparams] = t->text;
            nparams++;
            pmods[nparams - 1] = cur_mod;
            cur_mod = 0;
            expect_name = false;
        }
    }

    /* 构建宏体：丢弃注释与 %dnl 之后的内容；%N 与形参名转为 TK_PARAM */
    TokVec body;
    tv_init(&body);
    for (size_t i = bi; i < tv->n; i++) {
        Tok *t = &tv->v[i];
        if (t->kind == TK_COMMENT) {
            break;
        }
        if (t->kind == TK_MREF && strcasecmp(t->text, "dnl") == 0) {
            break;
        }
        /* `%*?` / `%*??` / `%,` 在词法上是散件（% + * + ? / % + ,），
         * 单行宏体里合成一个记号，语义交给 substitute_args。 */
        if (t->kind == TK_LITPCT && strcmp(t->text, "%") == 0 &&
            i + 1 < tv->n) {
            const Tok *n1 = &tv->v[i + 1];
            if (n1->kind == TK_PUNCT && strcmp(n1->text, ",") == 0 &&
                !n1->sp_before) {
                Tok mk = {0};
                mk.kind = TK_MREF;
                mk.text = str_dup(",");
                mk.line = t->line;
                mk.col = t->col;
                mk.sp_before = t->sp_before;
                mk.sp_count = t->sp_count;
                mk.ws = t->ws ? str_dup(t->ws) : NULL;
                tv_push(&body, mk);
                i += 1;
                continue;
            }
            if (n1->kind == TK_PUNCT && strcmp(n1->text, "*") == 0 &&
                !n1->sp_before && i + 2 < tv->n) {
                const Tok *n2 = &tv->v[i + 2];
                /* `?` 不是标识符起始字符，词法上按标点给出（`??` 是两个
                 * 标点），三种形态都要收。 */
                bool is_q = (n2->kind == TK_IDENT || n2->kind == TK_PUNCT) &&
                            n2->text[0] == '?' && !n2->sp_before;
                bool qqmark = false;
                size_t eat = 2;
                if (is_q && strcmp(n2->text, "??") == 0) {
                    qqmark = true;
                } else if (is_q && n2->text[1] == '\0' && i + 3 < tv->n) {
                    const Tok *n3 = &tv->v[i + 3];
                    if ((n3->kind == TK_IDENT || n3->kind == TK_PUNCT) &&
                        strcmp(n3->text, "?") == 0 && !n3->sp_before) {
                        qqmark = true;
                        eat = 3;
                    }
                }
                if (is_q) {
                    Tok mk = {0};
                    mk.kind = TK_MREF;
                    mk.text = str_dup(qqmark ? "*??" : "*?");
                    mk.line = t->line;
                    mk.col = t->col;
                    mk.sp_before = t->sp_before;
                    mk.sp_count = t->sp_count;
                    mk.ws = t->ws ? str_dup(t->ws) : NULL;
                    tv_push(&body, mk);
                    i += eat;
                    continue;
                }
            }
        }
        if (t->kind == TK_MREF && all_digits_str(t->text)) {
            long idx = strtol(t->text, NULL, 10);
            if (idx > nparams) {
                diag_error_c_at("PP020", file, t->line, t->col,
                                "parameter %%%ld out of range in macro '%s' "
                                "(%d parameter(s))",
                                idx, name, nparams);
                tv_free(&body);
                free(pnames);
                free(pmods);
                return;
            }
            Tok p = {0};
            p.kind = TK_PARAM;
            p.text = str_dup(t->text);
            p.line = t->line;
            p.col = t->col;
            p.sp_before = t->sp_before;
            p.sp_count = t->sp_count;
            p.ws = t->ws ? str_dup(t->ws) : NULL;
            p.index = (int)idx;
            tv_push(&body, p);
            continue;
        }
        /* 形参名（大小写敏感）在宏体中以裸标识符出现时按参数引用处理；
         * 字符串字面量是 TK_STRING，不受影响。 */
        if (t->kind == TK_IDENT) {
            bool converted = false;
            for (int k = 0; k < nparams; k++) {
                if (strcmp(pnames[k], t->text) == 0) {
                    Tok p = {0};
                    p.kind = TK_PARAM;
                    p.text = str_dup(t->text);
                    p.line = t->line;
                    p.col = t->col;
                    p.sp_before = t->sp_before;
                    p.sp_count = t->sp_count;
                    p.ws = t->ws ? str_dup(t->ws) : NULL;
                    p.index = k + 1;
                    tv_push(&body, p);
                    converted = true;
                    break;
                }
            }
            if (converted) {
                continue;
            }
        }
        tv_push(&body, tok_clone(t));
    }
    free(pnames);

    Macro *m = macro_new(name, kind, icase, nparams);
    m->param_mod = pmods; /* 所有权移交 */
    m->paren_decl = paren_decl;
    tv_free(&m->body);
    m->body = body;

    if (kind == MK_EAGER) {
        /* %xdefine：定义时展开（沿用当前嵌套深度） */
        if (!pp_expand(pp, file, &m->body, depth)) {
            macro_free(m);
            return;
        }
    } else if (kind == MK_NUM) {
        /* %assign / %iassign：展开后求值，只存数值（ADR-0051 D1）。字符常量
         * 同样按 1..8 字节小端打包成整数；折叠成功后在定义点发一条告警
         * 指路——把它当字符串用会静默写出与 NASM 不同的字节（ADR-0051 D2）。 */
        if (!pp_expand(pp, file, &m->body, depth)) {
            macro_free(m);
            return;
        }
        /* 先求值：空常量、超 8 字节、双引号三处校验都在 expr_eval 里，
         * 先判形态会让它们绕过校验。 */
        int64_t val;
        if (pp->use_loaded[1]) { /* smartalign 包加载后才认 `$`/`$$` */
            pp_resolve_here(pp, &m->body);
        }
        if (!expr_eval(&m->body, 0, m->body.n, &val, file)) {
            macro_free(m);
            return;
        }
        if (m->body.n == 1 && m->body.v[0].kind == TK_STRING &&
            expr_charconst_nbytes(m->body.v[0].text) >= 2) {
            /* 只有 ≥2 字节才会「按数值用就丢字节」（`db ch` 丢 'b'）。单字节
             * （`'A'`）折成字符码不丢信息，`%define` 之后字节一样。
             *
             * 单/双引号不处理转义（ADR-0069 D1），所以 `'\n'` 是 2 字节、
             * 也会走到这里——它的原意通常是「换行符」，此时建议改 `%define`
             * 是错的，该指路到反引号常量。 */
            if (strchr(m->body.v[0].text, '\\')) {
                diag_warn_c("PP027", file, line,
                            "character constant %s folded into %lld in "
                            "'%%%s %s'; single quotes do not process escapes, "
                            "so the backslash is a literal byte -- use a "
                            "backquoted constant for the escape",
                            m->body.v[0].text, (long long)val, dname, name);
            } else {
                diag_warn_c("PP027", file, line,
                            "character constant %s folded into %lld in "
                            "'%%%s %s'; use %%define for a string macro",
                            m->body.v[0].text, (long long)val, dname, name);
            }
        }
        m->value = val;
        tv_free(&m->body);
        tv_init(&m->body);
    }

    /* `%assign` 的语义就是可重复赋值（`%rep` 里的计数器），替换旧定义
     * 不告警（ADR-0031 D8）；单行宏（`%define`/`%xdefine` 族）同样静默，
     * 与 NASM 一致（ADR-0040 D2）。 */
    ms_put(store, m);
}

static void handle_undef(PP *pp, const char *file, TokVec *tv) {
    int line = tv->v[0].line;
    MacroStore *store = NULL;
    const char *name = NULL;
    int nk = tv->n < 2 ? 0 : name_target(pp, file, &tv->v[1], &store, &name);
    if (nk <= 0) {
        if (nk == 0) {
            diag_error_c("PP008", file, line, "%%undef requires a macro name");
        }
        return;
    }
    /* 两个命名空间独立存储，同名定义分别删除；上下文局部名只在本层删 */
    bool removed = ms_remove(store, name);
    if (nk == 1 && ms_remove(pp->mmacros, name)) {
        removed = true;
    }
    /* 未定义即无事可删：NASM 静默，这里也不告警（ADR-0040 D3）。 */
    (void)removed;
}

/* %defalias / %idefalias NAME TARGET：宏别名。
 *
 * 别名**不复制宏体**：展开时按 TARGET 的当前定义重定向，因此 TARGET 之后
 * 被重定义或删除，别名跟着变（NASM 5.3.3 的语义）。存储上是一个 MK_ALIAS
 * 条目，target 里只放名字。 */
static void handle_defalias(PP *pp, const char *file, TokVec *tv, bool icase) {
    int line = tv->v[0].line;
    if (tv->n < 3 || tv->v[1].kind != TK_IDENT || tv->v[2].kind != TK_IDENT) {
        diag_error_c("PP008", file, line,
                     "%%%s requires an alias name and a target name",
                     tv->v[0].text);
        return;
    }
    Macro *m = macro_new(tv->v[1].text, MK_ALIAS, icase, 0);
    m->target = str_dup(tv->v[2].text);
    /* 单行宏重定义静默替换：与 NASM 一致（ADR-0040 D2）。 */
    ms_put(pp->macros, m);
}

/* %undefalias NAME：只删别名，普通宏与多行宏不受影响。 */
static void handle_undefalias(PP *pp, const char *file, TokVec *tv) {
    int line = tv->v[0].line;
    if (tv->n < 2 || tv->v[1].kind != TK_IDENT) {
        diag_error_c("PP008", file, line, "%%undefalias requires an alias name");
        return;
    }
    const Macro *m = ms_find(pp->macros, tv->v[1].text);
    if (!m) {
        m = ms_find_icase(pp->macros, tv->v[1].text);
    }
    if (m && m->kind == MK_ALIAS) {
        ms_remove(pp->macros, m->name);
    }
}

/* %aliases on|off：全局开关。off 时别名按未定义处理（原样留在输出里）。 */
static void handle_aliases(PP *pp, const char *file, TokVec *tv) {
    int line = tv->v[0].line;
    if (tv->n < 2 || tv->v[1].kind != TK_IDENT) {
        diag_error_c("PP008", file, line, "%%aliases requires on or off");
        return;
    }
    if (strcasecmp(tv->v[1].text, "on") == 0) {
        pp->aliases_off = false;
    } else if (strcasecmp(tv->v[1].text, "off") == 0) {
        pp->aliases_off = true;
    } else {
        diag_error_c_at("PP008", file, tv->v[1].line, tv->v[1].col,
                        "%%aliases expects 'on' or 'off'");
    }
}

/* %clear：清空单行宏表；`%clear defalias` 只清别名。
 * 多行宏定义（MK_MULTI）两种情况都不动——NASM 的 %clear 只清单行宏。 */
static void handle_clear(PP *pp, const char *file, TokVec *tv) {
    (void)file;
    if (tv->n >= 2 && tv->v[1].kind == TK_IDENT &&
        strcasecmp(tv->v[1].text, "defalias") == 0) {
        ms_clear_alias(pp->macros);
        return;
    }
    ms_clear_single(pp->macros);
}

/* %unmacro：只删除多行宏命名空间中的定义（与 %undef 的联合删除区分） */
static void handle_unmacro(PP *pp, const char *file, TokVec *tv) {
    int line = tv->v[0].line;
    if (tv->n < 2 || tv->v[1].kind != TK_IDENT) {
        diag_error_c("PP008", file, line, "%%unmacro requires a macro name");
        return;
    }
    bool removed = ms_remove(pp->mmacros, tv->v[1].text);
    if (!removed && !pp->loading_package) {
        diag_warn_c("PP026", file, line, "multi-line macro '%s' is not defined",
                    tv->v[1].text);
    }
}

/* %unimacro：与 %unmacro 同语义（ADR-0076 D6）。计数不参与定位——NASM
 * 也只按名删多行宏定义，签名不匹配时静默成功；「未定义」沿用 %unmacro 的
 * PP026 告警（严格侧）。内嵌包源码里用它清空同名宏，NASM 不告警，故加载
 * 期间同样静默（ADR-0081 D2）。 */
static void handle_unimacro(PP *pp, const char *file, TokVec *tv) {
    int line = tv->v[0].line;
    if (tv->n < 2 || tv->v[1].kind != TK_IDENT) {
        diag_error_c("PP008", file, line, "%%unimacro requires a macro name");
        return;
    }
    bool removed = ms_remove(pp->mmacros, tv->v[1].text);
    if (!removed && !pp->loading_package) {
        diag_warn_c("PP026", file, line,
                    "multi-line macro '%s' is not defined", tv->v[1].text);
    }
}

/* ---------------- %include ---------------- */

/* 取路径的目录部分（最后一个 / 或 \ 之前），无分隔符时返回 "." */
static char *dir_of(const char *path) {
    const char *sep = strrchr(path, '/');
    const char *bsep = strrchr(path, '\\');
    if (bsep && (!sep || bsep > sep)) {
        sep = bsep;
    }
    if (!sep) {
        return str_dup(".");
    }
    return str_dup_n(path, (size_t)(sep - path));
}

static bool file_exists(const char *path) {
    FILE *fp = fopen(path, "r");
    if (!fp) {
        return false;
    }
    fclose(fp);
    return true;
}

/* 是否为绝对路径：POSIX 以 / 开头；Windows 另接受 \ 与盘符形式 */
static bool is_absolute_path(const char *path) {
    if (!path || !*path) {
        return false;
    }
#ifdef _WIN32
    if (path[0] == '/' || path[0] == '\\') {
        return true;
    }
    if (((path[0] >= 'A' && path[0] <= 'Z') ||
         (path[0] >= 'a' && path[0] <= 'z')) && path[1] == ':') {
        return true;
    }
#endif
    return path[0] == '/';
}

/* 搜索顺序：绝对路径直接使用；相对路径按当前文件目录 → -I 目录 */
static char *find_include(PP *pp, const char *cur_file, const char *name) {
    if (is_absolute_path(name)) {
        return file_exists(name) ? str_dup(name) : NULL;
    }
    /* `%line` 改的是**显示名**，不是真实路径：相对搜索仍按实际在读的文件
     * 所在目录（ADR-0078 D6）。 */
    char *dir = dir_of(pp->cur_path ? pp->cur_path : cur_file);
    SBuf cand;
    sbuf_init(&cand);
    sbuf_printf(&cand, "%s/%s", dir, name);
    free(dir);
    char *path = sbuf_steal(&cand);
    if (file_exists(path)) {
        return path;
    }
    free(path);

    for (int i = 0; i < pp->n_include_dirs; i++) {
        sbuf_init(&cand);
        sbuf_printf(&cand, "%s/%s", pp->include_dirs[i], name);
        path = sbuf_steal(&cand);
        if (file_exists(path)) {
            return path;
        }
        free(path);
    }
    return NULL;
}

static bool pp_do_file(PP *pp, const char *path);
static void tv_slice(const TokVec *src, size_t begin, size_t end, TokVec *dst);

/* 解析文件类指令的单个字符串参数：字符串常量，或展开为单个字符串常量的
 * 宏。成功时 *name_out 为解码后的文件名（调用方负责 free）。 */
static bool parse_file_arg(PP *pp, const char *file, TokVec *tv, int depth,
                           const char *dir_name, char **name_out) {
    int line = tv->v[0].line;
    if (tv->n < 2) {
        diag_error_c("PP050", file, line, "%%%s requires a quoted file name",
                     dir_name);
        return false;
    }
    TokVec arg;
    tv_slice(tv, 1, 2, &arg);
    if (arg.v[0].kind != TK_STRING && !pp_expand(pp, file, &arg, depth)) {
        tv_free(&arg);
        return false;
    }
    if (arg.n != 1 || arg.v[0].kind != TK_STRING) {
        diag_error_c("PP050", file, line, "%%%s requires a quoted file name",
                     dir_name);
        tv_free(&arg);
        return false;
    }
    size_t len = 0;
    *name_out = string_decode(file, &arg.v[0], &len);
    tv_free(&arg);
    return *name_out != NULL;
}

static void handle_include(PP *pp, const char *file, TokVec *tv, int depth) {
    int line = tv->v[0].line;
    char *name = NULL;
    if (!parse_file_arg(pp, file, tv, depth, "include", &name)) {
        return;
    }

    if (pp->include_depth >= pp->max_include) {
        diag_error_c("PP051", file, line, "%%include nesting exceeds %d levels",
                     pp->max_include);
        free(name);
        return;
    }
    char *path = find_include(pp, file, name);
    if (!path) {
        diag_error_c("PP052", file, line, "include file '%s' not found", name);
        free(name);
        return;
    }
    pp->include_depth++;
    pp_do_file(pp, path);
    pp->include_depth--;
    free(path);
    free(name);
}

/* %depend：按 %include 的搜索顺序定位文件并记录依赖，但不包含其内容 */
static void handle_depend(PP *pp, const char *file, TokVec *tv, int depth) {
    int line = tv->v[0].line;
    char *name = NULL;
    if (!parse_file_arg(pp, file, tv, depth, "depend", &name)) {
        return;
    }
    char *path = find_include(pp, file, name);
    if (!path) {
        diag_error_c("PP053", file, line, "depend file '%s' not found", name);
        free(name);
        return;
    }
    dep_add(pp, path);
    free(path);
    free(name);
}

/* ================================================================
 * 条件指令（%if 系列）
 * ================================================================ */

typedef struct CondFrame {
    const char *file;
    int  line;       /* %if 所在行 */
    bool parent;     /* 外层是否活动 */
    bool active;     /* 当前分支是否活动 */
    bool taken;      /* 是否已有分支命中 */
    bool seen_else;
} CondFrame;

typedef enum {
    CD_IF,
    CD_ELIF,
    CD_ELSE,
    CD_ENDIF
} CondKind;

typedef enum {
    CA_EXPR,   /* 表达式 */
    CA_DEF,    /* 宏已定义 */
    CA_NDEF,   /* 宏未定义 */
    CA_IDN,    /* 记号序列相同 */
    CA_NIDN,   /* 记号序列不同 */
    CA_IDNI,   /* 记号序列相同（忽略大小写） */
    CA_NIDNI,  /* 记号序列不同（忽略大小写） */
    CA_NUM,    /* 单个数字字面量 */
    CA_NNUM,   /* 不是单个数字字面量 */
    CA_STR,    /* 单个字符串字面量 */
    CA_NSTR,   /* 不是单个字符串字面量 */
    CA_TOKEN,  /* 单个记号 */
    CA_NTOKEN, /* 不是单个记号 */
    CA_EMPTY,  /* 空参数 */
    CA_NEMPTY, /* 非空参数 */
    CA_CTX,    /* 当前上下文名相同 */
    CA_NCTX,   /* 当前上下文名不同（或无上下文） */
    CA_ENV,    /* 环境变量存在且非空 */
    CA_NENV,   /* 环境变量不存在或为空 */
    CA_MDEF,   /* 多行宏已定义 */
    CA_NMDEF,  /* 多行宏未定义 */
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

static const struct {
    const char *name;
    CondKind kind;
    CondArg  arg;
} COND_DIRS[] = {
    { "if",        CD_IF,    CA_EXPR  },
    { "ifdef",     CD_IF,    CA_DEF   },
    { "ifndef",    CD_IF,    CA_NDEF  },
    { "ifidn",     CD_IF,    CA_IDN   },
    { "ifnidn",    CD_IF,    CA_NIDN  },
    { "ifidni",    CD_IF,    CA_IDNI  },
    { "ifnidni",   CD_IF,    CA_NIDNI },
    { "ifnum",     CD_IF,    CA_NUM   },
    { "ifnnum",    CD_IF,    CA_NNUM  },
    { "ifstr",     CD_IF,    CA_STR   },
    { "ifnstr",    CD_IF,    CA_NSTR  },
    { "iftoken",   CD_IF,    CA_TOKEN },
    { "ifntoken",  CD_IF,    CA_NTOKEN },
    { "ifempty",   CD_IF,    CA_EMPTY },
    { "ifnempty",  CD_IF,    CA_NEMPTY },
    { "ifctx",     CD_IF,    CA_CTX   },
    { "ifnctx",    CD_IF,    CA_NCTX  },
    { "ifenv",     CD_IF,    CA_ENV   },
    { "ifnenv",    CD_IF,    CA_NENV  },
    { "ifmacro",   CD_IF,    CA_MDEF  },
    { "ifnmacro",  CD_IF,    CA_NMDEF },
    { "ifdefalias",    CD_IF,   CA_DEFALIAS  },
    { "ifndefalias",   CD_IF,   CA_NDEFALIAS },
    { "ifdirective",   CD_IF,   CA_DIR   },
    { "ifndirective",  CD_IF,   CA_NDIR  },
    { "iffile",        CD_IF,   CA_FILE  },
    { "ifnfile",       CD_IF,   CA_NFILE },
    { "ifusable",      CD_IF,   CA_USABLE  },
    { "ifnusable",     CD_IF,   CA_NUSABLE },
    { "ifusing",       CD_IF,   CA_USING   },
    { "ifnusing",      CD_IF,   CA_NUSING  },
    { "elifdirective", CD_ELIF, CA_DIR   },
    { "elifndirective", CD_ELIF, CA_NDIR  },
    { "eliffile",      CD_ELIF, CA_FILE  },
    { "elifnfile",     CD_ELIF, CA_NFILE },
    { "elifusable",    CD_ELIF, CA_USABLE  },
    { "elifnusable",   CD_ELIF, CA_NUSABLE },
    { "elifusing",     CD_ELIF, CA_USING   },
    { "elifnusing",    CD_ELIF, CA_NUSING  },
    { "elifdefalias",  CD_ELIF, CA_DEFALIAS  },
    { "elifndefalias", CD_ELIF, CA_NDEFALIAS },
    { "elif",      CD_ELIF,  CA_EXPR  },
    { "elifdef",   CD_ELIF,  CA_DEF   },
    { "elifndef",  CD_ELIF,  CA_NDEF  },
    { "elifidn",   CD_ELIF,  CA_IDN   },
    { "elifnidn",  CD_ELIF,  CA_NIDN  },
    { "elifidni",  CD_ELIF,  CA_IDNI  },
    { "elifnidni", CD_ELIF,  CA_NIDNI },
    { "elifnum",   CD_ELIF,  CA_NUM   },
    { "elifnnum",  CD_ELIF,  CA_NNUM  },
    { "elifstr",   CD_ELIF,  CA_STR   },
    { "elifnstr",  CD_ELIF,  CA_NSTR  },
    { "eliftoken", CD_ELIF,  CA_TOKEN },
    { "elifntoken", CD_ELIF, CA_NTOKEN },
    { "elifempty", CD_ELIF,  CA_EMPTY },
    { "elifnempty", CD_ELIF, CA_NEMPTY },
    { "elifctx",   CD_ELIF,  CA_CTX   },
    { "elifnctx",  CD_ELIF,  CA_NCTX  },
    { "elifenv",   CD_ELIF,  CA_ENV   },
    { "elifnenv",  CD_ELIF,  CA_NENV  },
    { "elifmacro", CD_ELIF,  CA_MDEF  },
    { "elifnmacro", CD_ELIF, CA_NMDEF },
    { "else",      CD_ELSE,  CA_EXPR  },
    { "endif",     CD_ENDIF, CA_EXPR  }
};

#define COND_DIR_COUNT (sizeof COND_DIRS / sizeof COND_DIRS[0])

/* 当前是否处于活动区（未被任何假分支跳过） */
static bool pp_active(const PP *pp) {
    return pp->n_cond == 0 || pp->conds[pp->n_cond - 1].active;
}

static bool cond_lookup(const char *name, CondKind *kind, CondArg *arg) {
    for (size_t i = 0; i < COND_DIR_COUNT; i++) {
        if (strcasecmp(name, COND_DIRS[i].name) == 0) {
            *kind = COND_DIRS[i].kind;
            *arg = COND_DIRS[i].arg;
            return true;
        }
    }
    return false;
}

static bool cond_push(PP *pp, const char *file, int line,
                      bool parent, bool active) {
    if (pp->n_cond == pp->cap_cond) {
        size_t cap = pp->cap_cond ? pp->cap_cond * 2 : 8;
        CondFrame *p = realloc(pp->conds, cap * sizeof *p);
        if (!p) {
            diag_error_c("PP049", file, line, "out of memory in conditional stack");
            return false;
        }
        pp->conds = p;
        pp->cap_cond = cap;
    }
    CondFrame *f = &pp->conds[pp->n_cond++];
    f->file = file;
    f->line = line;
    f->parent = parent;
    f->active = active;
    f->taken = active;
    f->seen_else = false;
    return true;
}

/* 条件块不得跨文件/宏边界：把栈收缩回 base 并逐一报告未闭合块 */
static void cond_check_base(PP *pp, size_t base) {
    while (pp->n_cond > base) {
        CondFrame *f = &pp->conds[pp->n_cond - 1];
        diag_error_c("PP003", f->file, f->line,
                     "unterminated conditional block (missing %%endif)");
        pp->n_cond--;
    }
}

/* 参数末尾（跳过行尾注释记号，行/块注释均视为空白） */
static size_t arg_end(const TokVec *tv) {
    size_t e = tv->n;
    while (e > 1 && tok_is_comment(&tv->v[e - 1])) {
        e--;
    }
    return e;
}

/* ---------------- %pathsearch ---------------- */

/* %pathsearch NAME "file"：按 %include 的顺序查找文件，
 * 定义单行宏 NAME 为找到的完整路径（反引号字符串常量）。 */
static void handle_pathsearch(PP *pp, const char *file, TokVec *tv) {
    int line = tv->v[0].line;
    size_t end = arg_end(tv);
    if (end != 3 || tv->v[1].kind != TK_IDENT ||
        tv->v[2].kind != TK_STRING) {
        diag_error_c("PP054", file, line,
                     "%%pathsearch expects a macro name and a quoted file name");
        return;
    }
    size_t len = 0;
    char *name = string_decode(file, &tv->v[2], &len);
    if (!name) {
        return;
    }
    char *path = find_include(pp, file, name);
    if (!path) {
        diag_error_c("PP055", file, line, "pathsearch file '%s' not found", name);
        free(name);
        return;
    }
    define_str_macro(pp, file, line, tv->v[1].text, path, strlen(path),
                     false);
    free(path);
    free(name);
}

static bool macro_defined(const PP *pp, const char *name) {
    /* `%ifdef A` 跟着别名走到真正承载宏体的那一项：NASM 的 `%defalias A B`
     * 在 B 未定义时不算 A 已定义（6.x 包里那个少一个下划线的别名就靠
     * 这条判假）。`%ifdefalias` 另有入口，仍只看别名项本身。 */
    const Macro *m = pp->aliases_off ? NULL : macro_resolve(pp, name);
    if (m && m->kind == MK_ALIAS) {
        m = NULL; /* 成环或目标缺失 */
    }
    return (m != NULL) ||
           ms_find(pp->mmacros, name) != NULL ||
           ms_find_icase(pp->mmacros, name) != NULL;
}

/* %if 表达式：先宏展开，再按 int64 求值 */
/* %if 表达式：先宏展开，再按 int64 求值。negate 供 %isn() 复用（ADR-0077 D8）：
 * 求值失败一律为 false，取反只作用于**求值成功**的结果。 */
static bool cond_expr(PP *pp, const char *file, TokVec *tv, bool negate) {
    TokVec sub;
    tv_clone(&sub, tv);
    tv_remove(&sub, 0, 1);
    tv_strip_comments(&sub);
    if (sub.n == 0) {
        diag_error_c_at("PP004", file, tv->v[0].line, tv_col(tv, 0),
                        "expected expression in conditional directive");
        tv_free(&sub);
        return false;
    }
    bool ok = pp_expand(pp, file, &sub, 0);
    int64_t v = 0;
    if (ok) {
        ok = expr_eval(&sub, 0, sub.n, &v, file);
    }
    tv_free(&sub);
    return ok && ((v != 0) != negate);
}

/* %ifdef / %ifndef 的宏名要求恰好一个标识符 */
static bool cond_defined(PP *pp, const char *file, TokVec *tv,
                         const char *dir, bool want_defined) {
    size_t end = arg_end(tv);
    if (end != 2) {
        diag_error_c_at("PP005", file, tv->v[0].line, tv_col(tv, 0),
                        "%%%s expects exactly one macro name", dir);
        return false;
    }
    const Tok *t = &tv->v[1];
    if (t->kind != TK_IDENT && t->kind != TK_MREF) {
        diag_error_c_at("PP005", file, t->line, t->col, "%%%s expects a macro name",
                        dir);
        return false;
    }
    bool exists = macro_defined(pp, t->text);
    /* 预处理器函数在 `%` 前缀命名空间里（实测 %isdef(%strlen)=1、
     * %isdef(strlen)=0），故只对 TK_MREF 拼写认账（ADR-0077 D8）。 */
    if (!exists && t->kind == TK_MREF && ppfunc_lookup(t->text)) {
        exists = true;
    }
    return want_defined ? exists : !exists;
}

/* %ifdefalias / %ifndefalias：只认 MK_ALIAS 条目（普通宏不算）。 */
static bool cond_alias(PP *pp, const char *file, TokVec *tv,
                       const char *dir, bool want_defined) {
    size_t end = arg_end(tv);
    if (end != 2 || tv->v[1].kind != TK_IDENT) {
        diag_error_c_at("PP005", file, tv->v[0].line, tv_col(tv, 0),
                        "%%%s expects exactly one alias name", dir);
        return false;
    }
    const Macro *m = ms_find(pp->macros, tv->v[1].text);
    if (!m) {
        m = ms_find_icase(pp->macros, tv->v[1].text);
    }
    bool exists = (m != NULL && m->kind == MK_ALIAS);
    return want_defined ? exists : !exists;
}

/* %ifctx / %ifnctx：与上下文栈顶名字比较（大小写敏感） */
static bool cond_ctx(PP *pp, const char *file, TokVec *tv,
                     const char *dir, bool want_same) {
    size_t end = arg_end(tv);
    if (end != 2 || tv->v[1].kind != TK_IDENT) {
        diag_error_c_at("PP006", file, tv->v[0].line, tv_col(tv, 0),
                        "%%%s expects exactly one context name", dir);
        return false;
    }
    const char *cur = pp->n_ctx > 0 ? pp->ctx[pp->n_ctx - 1].name : NULL;
    bool same = cur != NULL && strcmp(cur, tv->v[1].text) == 0;
    return want_same ? same : !same;
}

/* %ifenv / %ifnenv：判断环境变量存在且非空。名字必须是单个标识符，
 * 不做宏展开；存在性由平台 getenv 决定。 */
static bool cond_env(const char *file, TokVec *tv, const char *dir,
                     bool want_set) {
    size_t end = arg_end(tv);
    if (end != 2 ||
        (tv->v[1].kind != TK_IDENT && tv->v[1].kind != TK_MREF)) {
        diag_error_c_at("PP006", file, tv->v[0].line, tv_col(tv, 0),
                        "%%%s expects exactly one environment variable name",
                        dir);
        return false;
    }
    const char *val = getenv(tv->v[1].text);
    bool set = val != NULL && val[0] != '\0';
    return want_set ? set : !set;
}

/* %ifmacro / %ifnmacro：判断多行宏是否存在（含 %imacro 的不敏感定义）。
 * 参数恰好一个标识符；不展开。 */
static bool cond_macro(const PP *pp, const char *file, TokVec *tv,
                       const char *dir, bool want_defined) {
    size_t end = arg_end(tv);
    if (end != 2 ||
        (tv->v[1].kind != TK_IDENT && tv->v[1].kind != TK_MREF)) {
        diag_error_c_at("PP005", file, tv->v[0].line, tv_col(tv, 0),
                        "%%%s expects exactly one macro name", dir);
        return false;
    }
    bool exists = ms_find(pp->mmacros, tv->v[1].text) != NULL ||
                  ms_find_icase(pp->mmacros, tv->v[1].text) != NULL;
    return want_defined ? exists : !exists;
}

static void tv_slice(const TokVec *src, size_t begin, size_t end, TokVec *dst) {
    tv_init(dst);
    for (size_t i = begin; i < end; i++) {
        tv_push(dst, tok_clone(&src->v[i]));
    }
}

/* 解析别名链，拿到真正承载宏体的那一项（成环或目标缺失返回 NULL）。 */
static const Macro *macro_resolve(const PP *pp, const char *name) {
    const Macro *m = ms_find(pp->macros, name);
    if (!m) {
        m = ms_find_icase(pp->macros, name);
    }
    int guard = 0;
    while (m && m->kind == MK_ALIAS && guard++ < 64) {
        const Macro *t = ms_find(pp->macros, m->target);
        if (!t) {
            t = ms_find_icase(pp->macros, m->target);
        }
        m = t;
    }
    return m;
}

/* 找与 tv[open]（`[`）配对的 `]`：只把嵌套的 `%[` 计入深度。 */
static bool find_bracket(const TokVec *tv, size_t open, size_t *close) {
    int nest = 0;
    for (size_t k = open + 1; k < tv->n; k++) {
        const Tok *t = &tv->v[k];
        if (t->kind == TK_LITPCT && strcmp(t->text, "%") == 0 &&
            k + 1 < tv->n && tv->v[k + 1].kind == TK_PUNCT &&
            strcmp(tv->v[k + 1].text, "[") == 0) {
            nest++;
            k++;
            continue;
        }
        if (t->kind == TK_PUNCT && strcmp(t->text, "]") == 0) {
            if (nest > 0) {
                nest--;
                continue;
            }
            *close = k;
            return true;
        }
    }
    return false;
}

/* `%[...]`：宏间接引用。括号内**完整展开**后取渲染文本当名字，名字若指向
 * 宏再展开一层；否则把展开结果本身当内容接上去。
 *
 * 判据是 NASM 实测（不是「看起来该单层」）：`%define n bar` + `%define
 * bar 7` 下 `%[n]` 出 7、`%[foo_%[name]]`（name→bar、bar→7）出 `foo_7`
 * 而不是 `foo_bar`——括号内是被完整展开的。 */
static bool handle_mref_bracket(PP *pp, const char *file, TokVec *tv,
                                size_t *pi, int depth) {
    size_t i = *pi;
    size_t close = 0;
    if (!find_bracket(tv, i + 1, &close)) {
        diag_error_c_at("PP076", file, tv->v[i].line, tv->v[i].col,
                        "unterminated %%[...] macro reference");
        return false;
    }
    TokVec inner;
    tv_slice(tv, i + 2, close, &inner);
    bool ok = pp_expand(pp, file, &inner, depth + 1);

    SBuf sb;
    sbuf_init(&sb);
    for (size_t k = 0; ok && k < inner.n; k++) {
        render_token(&inner.v[k], pp->prefix, false, &sb);
    }
    char *name = sbuf_steal(&sb);
    if (!name) {
        name = str_dup("");
    }
    if (!ok) {
        free(name);
        tv_free(&inner);
        return false;
    }

    const Tok *pct = &tv->v[i];
    /* NASM 允许 `%[...]` 直接贴在标识符/数字两侧：`FOO_%[N]` 先粘成
     * `FOO_16` 再参与宏展开。smartalign 包里的
     * `__?ALIGN_%[__?BITS?__]BIT_GROUP?__` 就靠这条规则。 */
    bool has_left = false;
    size_t left = i;
    if (i > 0 && pct->sp_before == 0 && tv->v[i + 1].sp_before == 0) {
        const Tok *p = &tv->v[i - 1];
        if (p->kind == TK_IDENT || p->kind == TK_NUMBER) {
            has_left = true;
            left = i - 1;
        }
    }
    bool has_right = false;
    size_t right = close;
    if (close + 1 < tv->n && tv->v[close + 1].sp_before == 0) {
        const Tok *q = &tv->v[close + 1];
        if (q->kind == TK_IDENT || q->kind == TK_NUMBER) {
            has_right = true;
            right = close + 1;
        }
    }

    TokVec mt;
    tv_init(&mt);
    if (has_left || has_right) {
        SBuf merged;
        sbuf_init(&merged);
        if (has_left) {
            render_token(&tv->v[left], pp->prefix, false, &merged);
        }
        sbuf_puts(&merged, name);
        if (has_right) {
            render_token(&tv->v[right], pp->prefix, false, &merged);
        }
        char *text = sbuf_steal(&merged);
        int line = has_left ? tv->v[left].line : pct->line;
        int col = has_left ? tv->v[left].col : pct->col;
        bool lex_ok = pp_lex(pp, file, line, text, false, &mt);
        free(text);
        if (!lex_ok) {
            free(name);
            tv_free(&inner);
            tv_free(&mt);
            return false;
        }
        if (mt.n > 0) {
            mt.v[0].sp_before = has_left ? tv->v[left].sp_before
                                         : pct->sp_before;
            mt.v[0].sp_count = has_left ? tv->v[left].sp_count
                                        : pct->sp_count;
            mt.v[0].col = col;
            const char *ws = has_left ? tv->v[left].ws : pct->ws;
            tok_set_ws(&mt.v[0], ws);
        }
        bool exp_ok = pp_expand(pp, file, &mt, depth + 1);
        free(name);
        tv_free(&inner);
        if (!exp_ok) {
            tv_free(&mt);
            return false;
        }
        tv_remove(tv, left, right - left + 1);
        tv_insert(tv, left, &mt);
        tv_free(&mt);
        pp->line_changed = true;
        *pi = left; /* 从粘合结果处重扫 */
        return true;
    }

    const Macro *m = macro_resolve(pp, name);
    TokVec rep;
    tv_init(&rep);
    if (m && m->kind != MK_MULTI && !exp_in_progress(pp, m)) {
        /* 名字指向宏：换成同名标识符交回主循环，函数式宏还能接着吃实参 */
        Tok nt = {0};
        nt.kind = TK_IDENT;
        nt.text = name;
        nt.line = pct->line;
        nt.col = pct->col;
        nt.sp_before = pct->sp_before;
        nt.sp_count = pct->sp_count;
        nt.ws = pct->ws ? str_dup(pct->ws) : NULL;
        tv_push(&rep, nt);
        *pi = i; /* 不前进：让标识符分支展开它 */
    } else {
        free(name);
        /* 展开结果本身即内容；接上去后跳过，不回扫 */
        if (inner.n > 0) {
            inner.v[0].sp_before = pct->sp_before;
            inner.v[0].sp_count = pct->sp_count;
            inner.v[0].col = pct->col;
            tok_set_ws(&inner.v[0], pct->ws);
        }
        size_t n = inner.n;
        tv_remove(tv, i, close + 1 - i);
        tv_insert(tv, i, &inner);
        tv_free(&inner);
        pp->line_changed = true;
        *pi = i + n;
        return true;
    }
    tv_free(&inner);
    tv_remove(tv, i, close + 1 - i);
    tv_insert(tv, i, &rep);
    tv_free(&rep);
    pp->line_changed = true;
    return true;
}

static bool tokvs_equal(const TokVec *a, const TokVec *b, bool icase) {
    if (a->n != b->n) {
        return false;
    }
    for (size_t i = 0; i < a->n; i++) {
        if (a->v[i].kind != b->v[i].kind) {
            return false;
        }
        int c = icase ? strcasecmp(a->v[i].text, b->v[i].text)
                      : strcmp(a->v[i].text, b->v[i].text);
        if (c != 0) {
            return false;
        }
    }
    return true;
}

/* %ifidn / %ifnidn / %ifidni / %ifnidni：顶层逗号分隔两个记号序列，
 * 两侧先宏展开再按 want_same 极性比较；参数不合法或展开失败一律为假 */
static bool cond_idn(PP *pp, const char *file, TokVec *tv,
                     const char *dir, bool icase, bool want_same) {
    size_t end = arg_end(tv);
    size_t comma = (size_t)-1;
    int depth = 0;
    for (size_t i = 1; i < end; i++) {
        const Tok *t = &tv->v[i];
        if (t->kind != TK_PUNCT) {
            continue;
        }
        if (strcmp(t->text, "(") == 0 || strcmp(t->text, "[") == 0 ||
            strcmp(t->text, "{") == 0) {
            depth++;
        } else if (strcmp(t->text, ")") == 0 || strcmp(t->text, "]") == 0 ||
                   strcmp(t->text, "}") == 0) {
            if (depth > 0) {
                depth--;
            }
        } else if (strcmp(t->text, ",") == 0 && depth == 0) {
            comma = i;
            break;
        }
    }
    if (comma == (size_t)-1) {
        diag_error_c_at("PP007", file, tv->v[0].line, tv_col(tv, 0),
                        "%%%s expects two arguments separated by ','", dir);
        return false;
    }

    TokVec left;
    TokVec right;
    tv_slice(tv, 1, comma, &left);
    tv_slice(tv, comma + 1, end, &right);
    bool ok = pp_expand(pp, file, &left, 0) && pp_expand(pp, file, &right, 0);
    bool same = ok && tokvs_equal(&left, &right, icase);
    tv_free(&left);
    tv_free(&right);
    return ok && same == want_same;
}

/* ---------------- %ifdirective / %iffile（ADR-0078） ---------------- */

/* 预处理器指令名表（不含 '%'）。同步源：`pp_directive_depth()` 的分派链、
 * `COND_DIRS[]`（条件指令另走 cond_lookup）、`exec_line()` 的
 * `%macro`/`%imacro`/`%rmacro`/`%irmacro`/`%rep` 分支、`strip_dnl()` 的
 * `%dnl`。**新增指令时必须同时改这里**，否则 `%ifdirective` 会答 0
 * （ADR-0078 D2 的漂移风险就是这么来的）。 */
static const char *const PP_DIR_NAMES[] = {
    "define", "xdefine", "idefine", "ixdefine", "assign", "iassign",
    "undef", "defalias", "idefalias", "undefalias", "aliases", "clear",
    "unmacro", "unimacro", "include", "depend", "error", "warning", "fatal",
    "pathsearch", "rotate", "local", "exitrep", "exitmacro", "push", "pop",
    "repl", "defstr", "idefstr", "deftok", "ideftok", "strcat", "strlen",
    "substr", "endmacro", "endrep", "macro", "imacro", "rmacro", "irmacro",
    "rep", "dnl", "pragma", "line", "note", "use", NULL
};

/* 汇编伪指令名表。同步源是 `lang_asm.c` 的 `asm_body()` 分派链。
 * `equ` 单列——它是 `name equ expr` 的第二个记号，不在分派链上；
 * `times` **不列**——它是语句前缀，NASM 3.02 的 `%ifdirective times` 也是 0。 */
static const char *const ASM_DIR_NAMES[] = {
    "db", "dw", "dd", "dq", "resb", "resw", "resd", "resq",
    "float", "double", "global", "extern", "type", "org", "section", "align",
    "alignb", "sectalign", "bits", "cpu", "default", "struc", "endstruc",
    "istruc", "at", "iend", "equ", "incbin", NULL
};

static bool dir_in_list(const char *const *list, const char *name) {
    for (size_t i = 0; list[i]; i++) {
        if (strcasecmp(list[i], name) == 0) {
            return true;
        }
    }
    return false;
}

/* 名字是否为预处理器指令（不带 '%'）：条件指令在 COND_DIRS 里，其余在表里 */
static bool dir_is_preproc(const char *name) {
    CondKind k;
    CondArg  a;
    if (cond_lookup(name, &k, &a)) {
        return true;
    }
    return dir_in_list(PP_DIR_NAMES, name);
}

/* `%ifdirective` / `%isdirective()`：已展开的第一个记号是预处理器指令
 * （记号种类 TK_MREF，`%` 前缀已剥）或汇编伪指令（裸标识符）。
 * 引号串先解码再判（手册 5.7.10：`%ifdirective "%ifndef"` 等价于不带引号）。
 * **只看第一个记号**：多记号静默取首个（实测 `%ifdirective %define x` → 1、
 * `%ifdirective x %define` → 0，两边都不告警）。 */
static bool cond_dir(PP *pp, const char *file, const TokVec *sub, bool negate) {
    bool r = false;
    if (sub->n > 0) {
        const Tok *t = &sub->v[0];
        if (t->kind == TK_MREF) {
            r = dir_is_preproc(t->text);
        } else if (t->kind == TK_IDENT) {
            r = dir_in_list(ASM_DIR_NAMES, t->text);
        } else if (t->kind == TK_STRING) {
            size_t n = 0;
            char  *s = string_decode(file, t, &n);
            if (!s) {
                return false; /* 转义错误已由 string_decode 报出 */
            }
            if (s[0] == pp->prefix) {
                r = dir_is_preproc(s + 1);
            } else {
                r = dir_in_list(ASM_DIR_NAMES, s);
            }
            free(s);
        }
    }
    return negate ? !r : r;
}

/* 文件存在且是普通文件。不能只看 fopen：目录在 Windows 上打不开、在类 Unix
 * 上能打开，两种平台会给出不同答案（`%iffile "sub/"` 实测是 0）。 */
static bool file_is_readable(const char *path) {
#ifdef _WIN32
    struct _stat64 st;
    if (_stat64(path, &st) != 0) {
        return false;
    }
    return (st.st_mode & _S_IFREG) != 0;
#else
    struct stat st;
    if (stat(path, &st) != 0) {
        return false;
    }
    return S_ISREG(st.st_mode);
#endif
}

/* `%iffile` / `%isfile()`：实参必须是引号字符串（手册 5.7.12：**不搜索**
 * include 路径，要搜就用 `%pathsearch()` 包一层）。多余记号告警 `PP089`
 * 后忽略——与 NASM 的 `pp-trailing` 一致。 */
static bool cond_file(const char *file, const char *dir, const TokVec *tv,
                      const TokVec *sub, bool negate) {
    int line = tv->n > 0 ? tv->v[0].line : 0;
    int col = tv_col(tv, 0);
    if (sub->n < 1 || sub->v[0].kind != TK_STRING) {
        diag_error_c_at("PP087", file, line, col, "`%%%s' expects a file name",
                        dir);
        return false;
    }
    if (sub->n > 1) {
        diag_warn_c_at("PP089", file, line, col,
                       "trailing garbage after `%%%s' ignored", dir);
    }
    size_t n = 0;
    char  *path = string_decode(file, &sub->v[0], &n);
    if (!path) {
        return false;
    }
    bool found = file_is_readable(path);
    free(path);
    return negate ? !found : found;
}

/* `%ifusable`/`%ifusing` 与对应函数/负向形态（ADR-0081 D3）。
 * 包名先宏展开，裸标识符或引号串都收；多余记号告警后忽略。 */
static bool cond_use_pkg(PP *pp, const char *file, const TokVec *tv,
                         const TokVec *sub, bool loaded, bool negate,
                         const char *dir) {
    int line = tv->n > 0 ? tv->v[0].line : 0;
    int col = tv_col(tv, 0);
    if (sub->n < 1) {
        diag_error_c_at("PP098", file, line, col, "`%%%s' expects a package name",
                        dir);
        return false;
    }
    const Tok *t = &sub->v[0];
    char *name = NULL;
    if (t->kind == TK_STRING) {
        size_t n = 0;
        name = string_decode(file, t, &n);
        if (!name) {
            return false;
        }
    } else if (t->kind == TK_IDENT) {
        name = str_dup(t->text);
    } else {
        diag_error_c_at("PP098", file, line, col,
                        "`%%%s' expects a package name", dir);
        return false;
    }
    if (sub->n > 1) {
        diag_warn_c_at("PP100", file, line, col,
                       "trailing garbage after `%%%s' ignored", dir);
    }
    const UsePkg *pkg = use_pkg_find(name);
    bool r = false;
    if (pkg) {
        size_t idx = (size_t)(pkg - USE_PKGS);
        r = loaded ? pp->use_loaded[idx] : true;
    }
    free(name);
    return negate ? !r : r;
}

/* %ifnum / %ifstr / %iftoken / %ifempty（及各自负向形式）：参数先宏展开，
 * 再判断形状，negate 取反结果；展开失败一律为假（与极性无关） */
static bool cond_kind(PP *pp, const char *file, TokVec *tv, CondArg arg,
                      bool negate, const char *dir) {
    TokVec sub;
    tv_clone(&sub, tv);
    tv_remove(&sub, 0, 1);
    tv_strip_comments(&sub);
    bool ok = pp_expand(pp, file, &sub, 0);
    bool r = false;
    bool neg_done = false; /* 极性已在子判定里处理过 */
    if (ok) {
        switch (arg) {
        case CA_DIR:
            r = cond_dir(pp, file, &sub, negate);
            neg_done = true;
            break;
        case CA_FILE:
            r = cond_file(file, dir, tv, &sub, negate);
            neg_done = true;
            break;
        case CA_USABLE:
            r = cond_use_pkg(pp, file, tv, &sub, false, negate, dir);
            neg_done = true;
            break;
        case CA_NUSABLE:
            r = cond_use_pkg(pp, file, tv, &sub, false, !negate, dir);
            neg_done = true;
            break;
        case CA_USING:
            r = cond_use_pkg(pp, file, tv, &sub, true, negate, dir);
            neg_done = true;
            break;
        case CA_NUSING:
            r = cond_use_pkg(pp, file, tv, &sub, true, !negate, dir);
            neg_done = true;
            break;
        case CA_NUM: {
            /* 手册 5.7.7：`%ifnum` 认「可带正负号的整数常量」，不是表达式。
             * `-1` 在记号层面是 `-` + `1` 两个记号，故先剥一层符号
             * （实测 `%isnum(-12)`/`%isnum(+12)` 均为 1，ADR-0077 D8）。 */
            size_t k = 0;
            if (sub.n > 0 && sub.v[0].kind == TK_PUNCT &&
                (strcmp(sub.v[0].text, "-") == 0 ||
                 strcmp(sub.v[0].text, "+") == 0)) {
                k = 1;
            }
            r = sub.n == k + 1 && sub.v[k].kind == TK_NUMBER;
            break;
        }
        case CA_STR:
            r = sub.n == 1 && sub.v[0].kind == TK_STRING;
            break;
        case CA_TOKEN:
            r = sub.n == 1;
            break;
        case CA_EMPTY:
            r = sub.n == 0;
            break;
        default:
            break;
        }
        if (negate && !neg_done) {
            r = !r;
        }
    }
    tv_free(&sub);
    return r;
}

static bool cond_eval(PP *pp, const char *file, TokVec *tv,
                      CondArg arg, const char *dir) {
    switch (arg) {
    case CA_EXPR:
        return cond_expr(pp, file, tv, false);
    case CA_DEF:
        return cond_defined(pp, file, tv, dir, true);
    case CA_NDEF:
        return cond_defined(pp, file, tv, dir, false);
    case CA_IDN:
        return cond_idn(pp, file, tv, dir, false, true);
    case CA_NIDN:
        return cond_idn(pp, file, tv, dir, false, false);
    case CA_IDNI:
        return cond_idn(pp, file, tv, dir, true, true);
    case CA_NIDNI:
        return cond_idn(pp, file, tv, dir, true, false);
    case CA_NUM:
        return cond_kind(pp, file, tv, CA_NUM, false, dir);
    case CA_NNUM:
        return cond_kind(pp, file, tv, CA_NUM, true, dir);
    case CA_STR:
        return cond_kind(pp, file, tv, CA_STR, false, dir);
    case CA_NSTR:
        return cond_kind(pp, file, tv, CA_STR, true, dir);
    case CA_TOKEN:
        return cond_kind(pp, file, tv, CA_TOKEN, false, dir);
    case CA_NTOKEN:
        return cond_kind(pp, file, tv, CA_TOKEN, true, dir);
    case CA_EMPTY:
        return cond_kind(pp, file, tv, CA_EMPTY, false, dir);
    case CA_NEMPTY:
        return cond_kind(pp, file, tv, CA_EMPTY, true, dir);
    case CA_DIR:
        return cond_kind(pp, file, tv, CA_DIR, false, dir);
    case CA_NDIR:
        return cond_kind(pp, file, tv, CA_DIR, true, dir);
    case CA_FILE:
        return cond_kind(pp, file, tv, CA_FILE, false, dir);
    case CA_NFILE:
        return cond_kind(pp, file, tv, CA_FILE, true, dir);
    case CA_USABLE:
    case CA_NUSABLE:
    case CA_USING:
    case CA_NUSING:
        return cond_kind(pp, file, tv, arg, false, dir);
    case CA_CTX:
        return cond_ctx(pp, file, tv, dir, true);
    case CA_NCTX:
        return cond_ctx(pp, file, tv, dir, false);
    case CA_ENV:
        return cond_env(file, tv, dir, true);
    case CA_NENV:
        return cond_env(file, tv, dir, false);
    case CA_MDEF:
        return cond_macro(pp, file, tv, dir, true);
    case CA_NMDEF:
        return cond_macro(pp, file, tv, dir, false);
    case CA_DEFALIAS:
        return cond_alias(pp, file, tv, dir, true);
    case CA_NDEFALIAS:
        return cond_alias(pp, file, tv, dir, false);
    }
    return false;
}

static void cond_handle(PP *pp, const char *file, TokVec *tv,
                        CondKind kind, CondArg arg, const char *dir) {
    int line = tv->v[0].line;

    switch (kind) {
    case CD_IF: {
        bool parent = pp_active(pp);
        bool value = false;
        if (parent) {
            int before = diag_error_count();
            value = cond_eval(pp, file, tv, arg, dir);
            if (diag_error_count() > before) {
                /* 条件参数非法：不压帧，避免 EOF 处再报未闭合的级联错误 */
                return;
            }
        }
        if (!cond_push(pp, file, line, parent, value)) {
            return;
        }
        break;
    }
    case CD_ELIF: {
        if (pp->n_cond == 0) {
            diag_error_c("PP001", file, line, "%%%s without matching %%if", dir);
            return;
        }
        CondFrame *f = &pp->conds[pp->n_cond - 1];
        if (f->seen_else) {
            diag_error_c("PP002", file, line, "%%%s after %%else", dir);
            return;
        }
        if (f->parent && !f->taken) {
            bool value = cond_eval(pp, file, tv, arg, dir);
            f->active = value;
            f->taken = value;
        } else {
            f->active = false;
        }
        break;
    }
    case CD_ELSE: {
        if (pp->n_cond == 0) {
            diag_error_c("PP001", file, line, "%%else without matching %%if");
            return;
        }
        CondFrame *f = &pp->conds[pp->n_cond - 1];
        if (f->seen_else) {
            diag_error_c("PP002", file, line, "%%else after %%else");
            return;
        }
        f->seen_else = true;
        f->active = f->parent && !f->taken;
        f->taken = true;
        break;
    }
    case CD_ENDIF:
        if (pp->n_cond == 0) {
            diag_error_c("PP001", file, line, "%%endif without matching %%if");
            return;
        }
        pp->n_cond--;
        break;
    }
}

/* 若首记号是条件指令则处理并返回 true */
static bool pp_cond_directive(PP *pp, const char *file, TokVec *tv) {
    if (tv->n == 0 || tv->v[0].kind != TK_MREF) {
        return false;
    }
    CondKind kind;
    CondArg arg;
    if (!cond_lookup(tv->v[0].text, &kind, &arg)) {
        return false;
    }
    cond_handle(pp, file, tv, kind, arg, tv->v[0].text);
    return true;
}

/* %error / %warning：消息中的宏会被展开，空消息使用默认文本 */
static void handle_user_diag(PP *pp, const char *file, TokVec *tv,
                             bool is_error, const char *fallback) {
    int line = tv->v[0].line;
    int col = tv->v[0].col;
    TokVec sub;
    tv_clone(&sub, tv);
    tv_remove(&sub, 0, 1);
    size_t end = sub.n;
    while (end > 0 && tok_is_comment(&sub.v[end - 1])) {
        end--;
    }
    tv_remove(&sub, end, sub.n - end);
    if (!pp_expand(pp, file, &sub, 0)) {
        /* 宏展开失败已报告：不再渲染或追加用户诊断 */
        tv_free(&sub);
        return;
    }

    SBuf sb;
    sbuf_init(&sb);
    pp_render(&sub, pp->prefix, &sb);
    tv_free(&sub);

    const char *msg = sb.data ? sb.data : "";
    while (*msg == ' ' || *msg == '\t') {
        msg++;
    }
    if (*msg == '\0') {
        msg = fallback;
    }
    if (is_error) {
        diag_error_c_at("PP071", file, line, col, "%s", msg);
    } else {
        diag_warn_c_at("PP072", file, line, col, "%s", msg);
    }
    sbuf_free(&sb);
}

/* `%note <msg>`（手册 5.12）：只往清单里写一行，控制台与错误输出都没有。
 * 消息走与 `%error`/`%warning` 相同的渲染路径（不加引号时单行宏会被展开），
 * 实测 `%note val is W` → `note: val is 42`。没有清单时是纯粹的 no-op
 * （NASM 同样什么都不输出）。汇编清单不渲染 note 行，见 ADR-0078 D4。 */
static void handle_note(PP *pp, const char *file, TokVec *tv) {
    TokVec sub;
    tv_clone(&sub, tv);
    tv_remove(&sub, 0, 1);
    size_t end = sub.n;
    while (end > 0 && tok_is_comment(&sub.v[end - 1])) {
        end--;
    }
    tv_remove(&sub, end, sub.n - end);
    /* 整个消息就是一个字符串常量时按字符串语义取文本（NASM 的清单里是
     * `note: plain`，不是 `note: "plain"`） */
    char *decoded = NULL;
    if (sub.n == 1 && sub.v[0].kind == TK_STRING) {
        size_t dn = 0;
        decoded = string_decode(file, &sub.v[0], &dn);
        if (!decoded) {
            tv_free(&sub);
            return;
        }
    }
    if (!pp_expand(pp, file, &sub, 0)) {
        tv_free(&sub);
        free(decoded);
        return;
    }
    SBuf sb;
    sbuf_init(&sb);
    if (decoded) {
        sbuf_puts(&sb, decoded);
    } else {
        pp_render(&sub, pp->prefix, &sb);
    }
    tv_free(&sub);
    free(decoded);
    const char *msg = sb.data ? sb.data : "";
    while (*msg == ' ' || *msg == '\t') {
        msg++;
    }
    if (pp->listing) {
        sbuf_puts(pp->listing, "; note: ");
        sbuf_puts(pp->listing, msg);
        sbuf_putc(pp->listing, '\n');
    }
    sbuf_free(&sb);
}

/* 命名空间是不是**当前** Mach-O 格式的 pragma 设施（ADR-0094 D3）：通用
 * 名 `macho` 通吃 macho32/macho64，带位宽的名字只在同名格式下成立。
 * 大小写不敏感（NASM 用 nasm_stricmp）。非 macho 格式一律不认，于是
 * `bin`/`elf64` 下同一个 pragma 静默无效——与实测一致。 */
static bool pragma_ns_is_macho(const PP *pp, const char *ns) {
    bool macho = pp->ofmt && (strcmp(pp->ofmt, "macho32") == 0 ||
                              strcmp(pp->ofmt, "macho64") == 0);
    if (!macho) {
        return false;
    }
    return strcasecmp(ns, "macho") == 0 || strcasecmp(ns, pp->ofmt) == 0;
}

/* `%pragma macho …`（ADR-0094 D1/D5）：目前只有 `subsections_via_symbols`
 * 会改产物（Mach-O 头 flags 0x2000，并关闭跳转短形择优）。未知子指令
 * 静默；只有命名空间没有子指令时 NASM 3.02 直接崩（实测 0xC0000005），
 * 复刻崩溃没有意义，按静默处理。 */
static void handle_pragma_macho(PP *pp, const char *file, TokVec *tv,
                                size_t end) {
    if (end < 3 || tv->v[2].kind != TK_IDENT) {
        return;
    }
    if (strcasecmp(tv->v[2].text, "subsections_via_symbols") != 0) {
        return;
    }
    if (end > 3) {
        diag_error_c_at("PP104", file, tv->v[3].line, tv->v[3].col,
                        "%%pragma %s subsections_via_symbols takes no argument",
                        tv->v[1].text);
        return;
    }
    if (pp->pragmas) {
        pp->pragmas->macho_subsections_via_symbols = true;
    }
}

/* `%pragma <namespace> <directive> [args…]`（手册 5.13）。**未知的 pragma
 * 不是错误**——这是手册明确写下的定位（前向兼容的开关面），与 tatum 其它
 * 「未知即报错」的口径相反，照抄。已实现的命名空间见 ADR-0078 D5；
 * 会改产物的 macho 命名空间见 ADR-0094。 */
static void handle_pragma(PP *pp, const char *file, TokVec *tv) {
    size_t end = arg_end(tv);
    if (end < 2) {
        return; /* 空 pragma：静默（实测 NASM 也给不出诊断） */
    }
    const Tok *ns = &tv->v[1];
    if (ns->kind != TK_IDENT) {
        return;
    }
    if (strcasecmp(ns->text, "ignore") == 0) {
        return;
    }
    if (strcasecmp(ns->text, "preproc") == 0) {
        if (end >= 3 && tv->v[2].kind == TK_IDENT &&
            strcasecmp(tv->v[2].text, "sane_empty_expansion") == 0) {
            pp->sane_empty = true;
        }
        return;
    }
    if (pragma_ns_is_macho(pp, ns->text)) {
        handle_pragma_macho(pp, file, tv, end);
        return;
    }
    if (strcasecmp(ns->text, "limit") != 0) {
        return; /* asm/list/output/debug/格式名：接受并忽略 */
    }
    if (end < 4 || tv->v[2].kind != TK_IDENT) {
        return;
    }
    const char *key = tv->v[2].text;
    const Tok  *val = &tv->v[3];
    if (val->kind != TK_NUMBER || !all_digits_str(val->text)) {
        diag_error_c_at("PP088", file, val->line, val->col,
                        "%%pragma limit expects a decimal value, got '%s'",
                        val->text);
        return;
    }
    long long v = strtoll(val->text, NULL, 10);
    if (strcasecmp(key, "rep") == 0) {
        pp->max_rep = v > INT_MAX ? INT_MAX : (int)v;
    } else if (strcasecmp(key, "macro-levels") == 0) {
        pp->max_depth = v > INT_MAX ? INT_MAX : (int)v;
    } else if (strcasecmp(key, "include") == 0) {
        pp->max_include = v > INT_MAX ? INT_MAX : (int)v;
    }
    /* 未知键静默忽略：NASM 同样不报错（实测 `%pragma limit nosuch 5`） */
}

/* `%line n[+m] [file]`（手册 5.14.1）：只改**报告**用的行号与文件名，
 * 与字节无关。`n` 是本行对应到原文件的行号，其后每行加 `m`（缺省 1）；
 * `%line 100+0` 让后续所有行同号（实测）。文件名可为引号串，其后的实参
 * 忽略（手册明说）。行号可以是 0。作用域是当前文件——`%include` 进新文件
 * 时由 `pp_do_stream()` 清零并还原（ADR-0078 D6）。 */
static void handle_line(PP *pp, const char *file, TokVec *tv) {
    size_t end = arg_end(tv);
    if (end < 2 || tv->v[1].kind != TK_NUMBER ||
        !all_digits_str(tv->v[1].text)) {
        diag_error_c_at("PP086", file, tv->v[0].line, tv->v[0].col,
                        "`%%line' expects a line number");
        return;
    }
    long base = strtol(tv->v[1].text, NULL, 10);
    long inc = 1;
    size_t k = 2;
    if (k + 1 < end && tv->v[k].kind == TK_PUNCT &&
        strcmp(tv->v[k].text, "+") == 0 && tv->v[k + 1].kind == TK_NUMBER &&
        all_digits_str(tv->v[k + 1].text)) {
        inc = strtol(tv->v[k + 1].text, NULL, 10);
        k += 2;
    }
    if (k < end && tv->v[k].kind == TK_STRING) {
        size_t n = 0;
        char  *nm = string_decode(file, &tv->v[k], &n);
        if (!nm) {
            return; /* 转义错误已由 string_decode 报出 */
        }
        free(pp->line_file);
        pp->line_file = nm;
    }
    /* 记号的 `line` 已经是**显示行号**（exec_line 传进去的就是它），故偏移要
     * 相对当前偏移再算一层：off_new 使下一行显示为 base + m（后缀那一步
     * `off += inc - 1` 由 exec_source 统一做）。 */
    pp->line_off = (int)(base - tv->v[0].line + pp->line_off);
    pp->line_inc = (int)(inc < 0 ? 0 : inc);
    pp->cur_line = (int)base;
}

/* 当前宏调用是否已用 %local 声明该名字 */
static bool is_local_name(const MacroFrame *mf, const char *name) {
    for (size_t i = 0; i < mf->n_locals; i++) {
        if (strcmp(mf->locals[i], name) == 0) {
            return true;
        }
    }
    return false;
}

/* %local name1, name2, ...：声明当前多行宏调用内的局部标识符。
 * 声明只影响后续宏体行；同一调用中重复声明报错。 */
static void handle_local_typed(PP *pp, const char *file, TokVec *tv);

static void handle_local(PP *pp, const char *file, TokVec *tv) {
    int line = tv->v[0].line;
    /* 带类型的形态是 TASM 局部变量（`%local t:dword`），与宏局部标签
     * 同名不同义，按冒号区分（ADR-0079 D5）。 */
    if (tv->n >= 4 && tv->v[1].kind == TK_IDENT &&
        tv->v[2].kind == TK_PUNCT && strcmp(tv->v[2].text, ":") == 0) {
        handle_local_typed(pp, file, tv);
        return;
    }
    MacroFrame *mf = pp->mframe;
    if (!mf) {
        diag_error_c("PP036", file, line, "%%local outside of a macro");
        return;
    }

    size_t end = tv->n;
    while (end > 1 && tok_is_comment(&tv->v[end - 1])) {
        end--;
    }
    if (end < 2) {
        diag_error_c("PP037", file, line, "%%local requires at least one name");
        return;
    }
    if (tv->v[end - 1].kind == TK_PUNCT &&
        strcmp(tv->v[end - 1].text, ",") == 0) {
        diag_error_c("PP038", file, line, "%%local expects identifier names");
        return;
    }

    size_t start = 1;
    while (start < end) {
        size_t stop = start;
        while (stop < end && !(tv->v[stop].kind == TK_PUNCT &&
                               strcmp(tv->v[stop].text, ",") == 0)) {
            stop++;
        }
        if (stop - start != 1 || tv->v[start].kind != TK_IDENT) {
            diag_error_c("PP038", file, line, "%%local expects identifier names");
            return;
        }
        const char *nm = tv->v[start].text;
        if (is_local_name(mf, nm)) {
            diag_error_c("PP039", file, line, "local name '%s' already declared",
                         nm);
            return;
        }
        if (mf->n_locals == mf->cap_locals) {
            size_t ncap = mf->cap_locals ? mf->cap_locals * 2 : 4;
            char **nv = (char **)realloc(mf->locals, ncap * sizeof(char *));
            if (!nv) {
                diag_oom();
            }
            mf->locals = nv;
            mf->cap_locals = ncap;
        }
        mf->locals[mf->n_locals++] = str_dup(nm);
        start = stop + 1;
    }
}

/* %rotate：把当前宏的实参列表左移 n 位（n 可为负，等价右移） */
static void handle_rotate(PP *pp, const char *file, TokVec *tv) {
    int line = tv->v[0].line;
    if (!pp->mframe) {
        diag_error_c("PP040", file, line, "%%rotate outside of a macro");
        return;
    }

    size_t end = tv->n;
    while (end > 1 && tok_is_comment(&tv->v[end - 1])) {
        end--;
    }
    TokVec sub;
    tv_slice(tv, 1, end, &sub);
    tv_strip_comments(&sub);
    if (sub.n == 0) {
        diag_error_c("PP041", file, line, "%%rotate requires a count");
        tv_free(&sub);
        return;
    }
    bool ok = pp_expand(pp, file, &sub, 0);
    int64_t n = 0;
    if (ok) {
        ok = expr_eval(&sub, 0, sub.n, &n, file);
    }
    tv_free(&sub);
    if (!ok) {
        return;
    }

    ArgList *a = &pp->mframe->args;
    size_t k = a->n;
    if (k == 0) {
        return;
    }
    int64_t r = n % (int64_t)k;
    if (r < 0) {
        r += (int64_t)k;
    }
    size_t shift = (size_t)r;
    if (shift == 0) {
        return;
    }
    TokVec *tmp = (TokVec *)malloc(shift * sizeof(TokVec));
    if (!tmp) {
        diag_oom();
    }
    memcpy(tmp, a->v, shift * sizeof(TokVec));
    memmove(a->v, a->v + shift, (k - shift) * sizeof(TokVec));
    memcpy(a->v + (k - shift), tmp, shift * sizeof(TokVec));
    free(tmp);
}

static void handle_exitrep(PP *pp, const char *file, TokVec *tv) {
    if (!pp->rep) {
        diag_error_c_at("PP043", file, tv->v[0].line, tv_col(tv, 0),
                        "%%exitrep outside of a %%rep block");
        return;
    }
    pp->rep->exit = true;
}

/* 当前宏是否已被 %exitmacro 终止 */
static bool macro_exiting(const PP *pp) {
    return pp->mframe && pp->mframe->exit;
}

static void handle_exitmacro(PP *pp, const char *file, TokVec *tv) {
    if (!pp->mframe) {
        diag_error_c_at("PP042", file, tv->v[0].line, tv_col(tv, 0),
                        "%%exitmacro outside of a macro");
        return;
    }
    pp->mframe->exit = true;
}

/* ---------------- 上下文栈（%push/%pop/%repl，ADR-0079） ---------------- */

static bool ctx_grow(PP *pp, const char *file, int line) {
    if (pp->n_ctx < pp->cap_ctx) {
        return true;
    }
    size_t ncap = pp->cap_ctx ? pp->cap_ctx * 2 : 8;
    PPCtx *nv = (PPCtx *)realloc(pp->ctx, ncap * sizeof(PPCtx));
    if (!nv) {
        diag_error_c("PP049", file, line, "out of memory in context stack");
        return false;
    }
    pp->ctx = nv;
    pp->cap_ctx = ncap;
    return true;
}

/* 上下文名之后的杂物：NASM 只告警并忽略，这里同义（PP093）。 */
static void ctx_warn_trailing(const char *file, const TokVec *tv, size_t from) {
    if (from < tv->n) {
        diag_warn_c("PP093", file, tv->v[from].line,
                    "trailing garbage after '%%%s' ignored", tv->v[0].text);
    }
}

/* %push [name]：压入新上下文；省略名字时是匿名上下文（name = NULL） */
static void handle_push(PP *pp, const char *file, TokVec *tv) {
    int line = tv->v[0].line;
    size_t end = arg_end(tv);
    const char *name = NULL;
    if (end > 1) {
        if (tv->v[1].kind != TK_IDENT) {
            diag_error_c("PP044", file, line,
                         "%%push expects a context identifier");
            return;
        }
        name = tv->v[1].text;
        ctx_warn_trailing(file, tv, end);
    }
    if (!ctx_grow(pp, file, line)) {
        return;
    }
    PPCtx *c = &pp->ctx[pp->n_ctx++];
    c->name = name ? str_dup(name) : NULL;
    c->number = ++pp->ctx_serial;
    c->locals = ms_new();
    if (!c->locals) {
        diag_error_c("PP049", file, line, "out of memory in context stack");
        pp->n_ctx--;
        free(c->name);
        return;
    }
}

static void ctx_pop(PP *pp) {
    PPCtx *top = &pp->ctx[pp->n_ctx - 1];
    ms_free(top->locals);
    free(top->name);
    pp->n_ctx--;
}

static void handle_pop(PP *pp, const char *file, TokVec *tv) {
    int line = tv->v[0].line;
    size_t end = arg_end(tv);
    if (pp->n_ctx == 0) {
        diag_error_c("PP046", file, line, "%%pop without matching %%push");
        return;
    }
    if (end > 1) {
        if (tv->v[1].kind != TK_IDENT) {
            diag_error_c("PP045", file, line,
                         "%%pop expects a context identifier");
            return;
        }
        /* 名字比较**大小写不敏感**（NASM 源码 nasm_stricmp）；
         * 不匹配时**不弹栈**——否则后续 %$name 会整体错位。 */
        const char *topname = pp->ctx[pp->n_ctx - 1].name;
        if (!topname || strcasecmp(topname, tv->v[1].text) != 0) {
            diag_error_c("PP092", file, line,
                         "'%%pop' in wrong context: %s, expected %s",
                         topname ? topname : "anonymous", tv->v[1].text);
            return;
        }
        if (end > 2) {
            ctx_warn_trailing(file, tv, end);
        }
    }
    ctx_pop(pp);
}

/* %repl [name]：替换栈顶上下文的名称；省略名字时变为匿名 */
static void handle_repl(PP *pp, const char *file, TokVec *tv) {
    int line = tv->v[0].line;
    size_t end = arg_end(tv);
    const char *name = NULL;
    if (end > 1) {
        if (tv->v[1].kind != TK_IDENT) {
            diag_error_c("PP047", file, line,
                         "%%repl expects a context identifier");
            return;
        }
        name = tv->v[1].text;
        if (end > 2) {
            ctx_warn_trailing(file, tv, end);
        }
    }
    if (pp->n_ctx == 0) {
        diag_error_c("PP048", file, line, "%%repl without matching %%push");
        return;
    }
    char *nname = name ? str_dup(name) : NULL;
    free(pp->ctx[pp->n_ctx - 1].name);
    pp->ctx[pp->n_ctx - 1].name = nname;
}

/* ---------------- 栈帧指令（%stacksize/%arg/%local，ADR-0079 D5） -------- */

/* 尺寸名 → 字节数（NASM 的 TOKEN_SIZE 表，与 parse_size 同源）。
 * 未知名字返回 0。 */
static int size_by_name(const char *s) {
    static const struct {
        const char *name;
        int bytes;
    } tab[] = {
        { "byte", 1 },   { "word", 2 },   { "dword", 4 },  { "qword", 8 },
        { "tword", 10 }, { "oword", 16 }, { "yword", 32 }, { "zword", 64 },
    };
    for (size_t i = 0; i < sizeof tab / sizeof tab[0]; i++) {
        if (!strcasecmp(s, tab[i].name)) {
            return tab[i].bytes;
        }
    }
    return 0;
}

/* 按栈槽粒度向上取整（NASM 的 `size = ALIGN(size, StackSize)`）。 */
static int sf_align(PP *pp, int size) {
    int g = pp->sf_stacksize > 0 ? pp->sf_stacksize : 2;
    return (size + g - 1) / g * g;
}

static Tok sf_tok(TokKind kind, char *text, int line) {
    Tok t;
    memset(&t, 0, sizeof t);
    t.kind = kind;
    t.text = text;
    t.line = line;
    return t;
}

/* 定义 `(寄存器±偏移)` 形态的**全局**单行宏（NASM define_stack_smacro）。
 * 记号间不设前导空白，渲染出来就是 `(ebp+8)`。 */
static void define_stack_macro(PP *pp, int line, const char *name, int offset) {
    TokVec b;
    tv_init(&b);
    tv_push(&b, sf_tok(TK_PUNCT, str_dup("("), line));
    tv_push(&b, sf_tok(TK_IDENT, str_dup(pp->sf_ptr), line));
    char num[32];
    if (offset < 0) {
        tv_push(&b, sf_tok(TK_PUNCT, str_dup("-"), line));
        snprintf(num, sizeof num, "%d", -offset);
    } else {
        tv_push(&b, sf_tok(TK_PUNCT, str_dup("+"), line));
        snprintf(num, sizeof num, "%d", offset);
    }
    tv_push(&b, sf_tok(TK_NUMBER, str_dup(num), line));
    tv_push(&b, sf_tok(TK_PUNCT, str_dup(")"), line));
    Macro *m = macro_new(name, MK_LAZY, false, 0);
    tv_free(&m->body);
    m->body = b;
    ms_put(pp->macros, m);
}

/* 解析 `NAME:SIZE` 形参，返回名字与对齐后的步长；失败返回 false（已报码）。
 * *ip 指向名字记号，成功时移到该声明之后。 */
static bool sf_parse_decl(PP *pp, const char *file, TokVec *tv, size_t end,
                          size_t *ip, const char **name, int *step,
                          const char *dname) {
    size_t i = *ip;
    if (i >= end || tv->v[i].kind != TK_IDENT) {
        diag_error_c("PP095", file, tv->v[0].line,
                     "%%%s expects 'NAME:SIZE' declarations", dname);
        return false;
    }
    const char *nm = tv->v[i].text;
    i++;
    if (i >= end || tv->v[i].kind != TK_PUNCT ||
        strcmp(tv->v[i].text, ":") != 0) {
        diag_error_c("PP095", file, tv->v[0].line,
                     "%%%s expects 'NAME:SIZE' declarations", dname);
        return false;
    }
    i++;
    if (i >= end || tv->v[i].kind != TK_IDENT) {
        diag_error_c("PP095", file, tv->v[0].line,
                     "%%%s is missing the size type of '%s'", dname, nm);
        return false;
    }
    int bytes = size_by_name(tv->v[i].text);
    if (!bytes) {
        diag_error_c("PP096", file, tv->v[0].line,
                     "'%s' is not a size type in %%%s", tv->v[i].text, dname);
        return false;
    }
    i++;
    *ip = i;
    *name = nm;
    *step = sf_align(pp, bytes);
    return true;
}

/* %stacksize flat|flat64|small|large：设定参数/局部量的基址与粒度。
 * 与 bits 无关，且是**全局**状态（NASM 用静态变量，ADR-0079 D5）。 */
static void handle_stacksize(PP *pp, const char *file, TokVec *tv) {
    int line = tv->v[0].line;
    size_t end = arg_end(tv);
    if (end < 2 || tv->v[1].kind != TK_IDENT) {
        diag_error_c("PP094", file, line,
                     "%%stacksize requires a stack model "
                     "(flat, flat64, small, large)");
        return;
    }
    const char *mod = tv->v[1].text;
    if (!strcasecmp(mod, "flat")) {
        pp->sf_stacksize = 4;
        pp->sf_ptr = "ebp";
        pp->sf_argoff = 8;
        pp->sf_localoff = 0;
    } else if (!strcasecmp(mod, "flat64")) {
        pp->sf_stacksize = 8;
        pp->sf_ptr = "rbp";
        pp->sf_argoff = 16;
        pp->sf_localoff = 0;
    } else if (!strcasecmp(mod, "large")) {
        pp->sf_stacksize = 2;
        pp->sf_ptr = "bp";
        pp->sf_argoff = 4;
        pp->sf_localoff = 0;
    } else if (!strcasecmp(mod, "small")) {
        pp->sf_stacksize = 2;
        pp->sf_ptr = "bp";
        pp->sf_argoff = 6;
        pp->sf_localoff = 0;
    } else {
        diag_error_c("PP094", file, line,
                     "'%%stacksize' invalid size type '%s'", mod);
    }
}

/* %arg a:dword, b:word …：定义参数名（全局单行宏，正向偏移，ADR-0079 D5） */
static void handle_arg(PP *pp, const char *file, TokVec *tv) {
    int line = tv->v[0].line;
    size_t end = arg_end(tv);
    size_t i = 1;
    if (i >= end) {
        diag_error_c("PP095", file, line,
                     "%%arg expects at least one 'NAME:SIZE' declaration");
        return;
    }
    int off = pp->sf_argoff;
    for (;;) {
        const char *nm = NULL;
        int step = 0;
        if (!sf_parse_decl(pp, file, tv, end, &i, &nm, &step, "arg")) {
            return;
        }
        define_stack_macro(pp, line, nm, off);
        off += step;
        if (i >= end) {
            break;
        }
        if (tv->v[i].kind == TK_PUNCT && strcmp(tv->v[i].text, ",") == 0) {
            i++;
            continue;
        }
        diag_error_c("PP095", file, line,
                     "%%arg expects ',' or end of line after a declaration");
        return;
    }
    pp->sf_argoff = off;
}

/* %local t:dword, u:word …：TASM 局部变量（负偏移）+ 累加 %$localsize。
 * 无冒号的形态是 tatum 既有的宏局部标签，不走这里（ADR-0079 D5）。 */
static void handle_local_typed(PP *pp, const char *file, TokVec *tv) {
    int line = tv->v[0].line;
    size_t end = arg_end(tv);
    /* TASM 的尾缀 `= LocalSize` 被忽略 */
    for (size_t k = 1; k < end; k++) {
        if (tv->v[k].kind == TK_PUNCT && strcmp(tv->v[k].text, "=") == 0) {
            end = k;
            break;
        }
    }
    size_t i = 1;
    int off = pp->sf_localoff;
    int total = 0;
    for (;;) {
        const char *nm = NULL;
        int step = 0;
        if (!sf_parse_decl(pp, file, tv, end, &i, &nm, &step, "local")) {
            return;
        }
        off += step; /* 先加后取负：第一个局部量在 -step 处 */
        define_stack_macro(pp, line, nm, -off);
        total += step;
        if (i >= end) {
            break;
        }
        if (tv->v[i].kind == TK_PUNCT && strcmp(tv->v[i].text, ",") == 0) {
            i++;
            continue;
        }
        diag_error_c("PP095", file, line,
                     "%%local expects ',' or end of line after a declaration");
        return;
    }
    pp->sf_localoff = off;
    /* %$localsize = 本指令的 total + 旧值（NASM assign_smacro 同义） */
    if (pp->n_ctx == 0) {
        diag_error_c("PP090", file, line,
                     "'%%$localsize': context stack is empty");
        return;
    }
    PPCtx *c = &pp->ctx[pp->n_ctx - 1];
    const Macro *old = ms_find(c->locals, "localsize");
    int64_t base = 0;
    if (old) {
        if (old->kind != MK_NUM) {
            diag_error_c("PP097", file, line,
                         "%%local needs %%$localsize defined by %%assign "
                         "in the current context");
            return;
        }
        base = old->value;
    } else {
        diag_error_c("PP097", file, line,
                     "%%local needs %%$localsize defined by %%assign "
                     "in the current context");
        return;
    }
    Macro *m = macro_new("localsize", MK_NUM, false, 0);
    tv_free(&m->body);
    tv_init(&m->body);
    m->value = base + total;
    ms_put(c->locals, m);
}

/* 字符串宏指令（实现位于宏执行引擎一节，因依赖实参切分工具） */
static void handle_defstr(PP *pp, const char *file, TokVec *tv,
                          bool icase);
static void handle_deftok(PP *pp, const char *file, TokVec *tv,
                          bool icase);
static void handle_strcat(PP *pp, const char *file, TokVec *tv);
static void handle_strlen(PP *pp, const char *file, TokVec *tv);
static void handle_substr(PP *pp, const char *file, TokVec *tv);

/* `%use <package>`：包名大小写不敏感，可裸写或带引号（ADR-0081 D1）。 */
static void handle_use(PP *pp, const char *file, TokVec *tv, int depth) {
    int line = tv->n > 0 ? tv->v[0].line : 0;
    int col = tv_col(tv, 0);
    TokVec sub;
    tv_clone(&sub, tv);
    tv_remove(&sub, 0, 1);
    tv_strip_comments(&sub);
    if (!pp_expand(pp, file, &sub, depth)) {
        tv_free(&sub);
        return;
    }
    if (sub.n < 1) {
        diag_error_c_at("PP098", file, line, col, "`%%use' expects a package name");
        tv_free(&sub);
        return;
    }
    const Tok *t = &sub.v[0];
    char *name = NULL;
    if (t->kind == TK_STRING) {
        size_t n = 0;
        name = string_decode(file, t, &n);
        if (!name) {
            tv_free(&sub);
            return;
        }
    } else if (t->kind == TK_IDENT) {
        name = str_dup(t->text);
    } else {
        diag_error_c_at("PP098", file, line, col,
                        "`%%use' expects a package name");
        tv_free(&sub);
        return;
    }
    if (sub.n > 1) {
        diag_warn_c_at("PP100", file, line, col,
                       "trailing garbage after `%%use' ignored");
    }
    const UsePkg *pkg = use_pkg_find(name);
    if (!pkg) {
        diag_error_c_at("PP099", file, line, col,
                        "unknown `%%use' package: `%s'", name);
    } else {
        size_t idx = (size_t)(pkg - USE_PKGS);
        if (!pp->use_loaded[idx]) {
            pp->use_loaded[idx] = true;
            if (strcmp(pkg->name, "masm") == 0) {
                pp->masm_loaded = true;
            }
            (void)pp_load_use_package(pp, pkg);
        }
    }
    free(name);
    tv_free(&sub);
}

/* 若首记号为指令则处理并返回 true（未知指令报错并消费），否则返回 false */
static bool pp_directive_depth(PP *pp, const char *file, TokVec *tv,
                               int depth) {
    Tok *d = &tv->v[0];
    if (d->kind != TK_MREF) {
        return false;
    }
    const char *name = d->text;

    if (mref_is_ctx_name(name)) {
        /* `%$name` / `%$$name` 是上下文局部名而非指令：落回普通语句路径，
         * 由 pp_expand 解析（ADR-0079 D2）。 */
        return false;
    }

    if (pp_cond_directive(pp, file, tv)) {
        return true;
    }

    if (strcasecmp(name, "define") == 0) {
        handle_define(pp, file, tv, MK_LAZY, false, depth);
    } else if (strcasecmp(name, "xdefine") == 0) {
        handle_define(pp, file, tv, MK_EAGER, false, depth);
    } else if (strcasecmp(name, "idefine") == 0) {
        handle_define(pp, file, tv, MK_LAZY, true, depth);
    } else if (strcasecmp(name, "ixdefine") == 0) {
        handle_define(pp, file, tv, MK_EAGER, true, depth);
    } else if (strcasecmp(name, "assign") == 0) {
        handle_define(pp, file, tv, MK_NUM, false, depth);
    } else if (strcasecmp(name, "iassign") == 0) {
        handle_define(pp, file, tv, MK_NUM, true, depth);
    } else if (strcasecmp(name, "undef") == 0) {
        handle_undef(pp, file, tv);
    } else if (strcasecmp(name, "defalias") == 0) {
        handle_defalias(pp, file, tv, false);
    } else if (strcasecmp(name, "idefalias") == 0) {
        handle_defalias(pp, file, tv, true);
    } else if (strcasecmp(name, "undefalias") == 0) {
        handle_undefalias(pp, file, tv);
    } else if (strcasecmp(name, "aliases") == 0) {
        handle_aliases(pp, file, tv);
    } else if (strcasecmp(name, "clear") == 0) {
        handle_clear(pp, file, tv);
    } else if (strcasecmp(name, "unmacro") == 0) {
        handle_unmacro(pp, file, tv);
    } else if (strcasecmp(name, "unimacro") == 0) {
        handle_unimacro(pp, file, tv);
    } else if (strcasecmp(name, "include") == 0) {
        handle_include(pp, file, tv, depth);
    } else if (strcasecmp(name, "use") == 0) {
        handle_use(pp, file, tv, depth);
    } else if (strcasecmp(name, "depend") == 0) {
        handle_depend(pp, file, tv, depth);
    } else if (strcasecmp(name, "error") == 0) {
        handle_user_diag(pp, file, tv, true, "user error");
    } else if (strcasecmp(name, "warning") == 0) {
        handle_user_diag(pp, file, tv, false, "user warning");
    } else if (strcasecmp(name, "fatal") == 0) {
        handle_user_diag(pp, file, tv, true, "user fatal");
        pp->fatal = true;
    } else if (strcasecmp(name, "pathsearch") == 0) {
        handle_pathsearch(pp, file, tv);
    } else if (strcasecmp(name, "note") == 0) {
        handle_note(pp, file, tv);
    } else if (strcasecmp(name, "pragma") == 0) {
        handle_pragma(pp, file, tv);
    } else if (strcasecmp(name, "line") == 0) {
        handle_line(pp, file, tv);
    } else if (strcasecmp(name, "rotate") == 0) {
        handle_rotate(pp, file, tv);
    } else if (strcasecmp(name, "local") == 0) {
        handle_local(pp, file, tv);
    } else if (strcasecmp(name, "stacksize") == 0) {
        handle_stacksize(pp, file, tv);
    } else if (strcasecmp(name, "arg") == 0) {
        handle_arg(pp, file, tv);
    } else if (strcasecmp(name, "exitrep") == 0) {
        handle_exitrep(pp, file, tv);
    } else if (strcasecmp(name, "exitmacro") == 0) {
        handle_exitmacro(pp, file, tv);
    } else if (strcasecmp(name, "push") == 0) {
        handle_push(pp, file, tv);
    } else if (strcasecmp(name, "pop") == 0) {
        handle_pop(pp, file, tv);
    } else if (strcasecmp(name, "repl") == 0) {
        handle_repl(pp, file, tv);
    } else if (strcasecmp(name, "defstr") == 0) {
        handle_defstr(pp, file, tv, false);
    } else if (strcasecmp(name, "idefstr") == 0) {
        handle_defstr(pp, file, tv, true);
    } else if (strcasecmp(name, "deftok") == 0) {
        handle_deftok(pp, file, tv, false);
    } else if (strcasecmp(name, "ideftok") == 0) {
        handle_deftok(pp, file, tv, true);
    } else if (strcasecmp(name, "strcat") == 0) {
        handle_strcat(pp, file, tv);
    } else if (strcasecmp(name, "strlen") == 0) {
        handle_strlen(pp, file, tv);
    } else if (strcasecmp(name, "substr") == 0) {
        handle_substr(pp, file, tv);
    } else if (strcasecmp(name, "endmacro") == 0) {
        diag_error_c_at("PP022", file, d->line, d->col,
                        "%%endmacro without matching %%macro");
    } else if (strcasecmp(name, "endrep") == 0) {
        diag_error_c_at("PP069", file, d->line, d->col,
                        "%%endrep without matching %%rep");
    } else {
        diag_error_c_at("PP070", file, d->line, d->col, "unknown directive '%c%s'",
                        pp->prefix, name);
    }
    return true;
}

bool pp_directive(PP *pp, const char *file, TokVec *tv) {
    return pp_directive_depth(pp, file, tv, 0);
}

/* ================================================================
 * 行处理与文件处理
 * ================================================================ */

/* 行源：文件或内存中的宏体/%rep 体。
 * 文件源有两条读入路径（ADR-0096）：ring == NULL 走原 fgets 按行路径；
 * 非 NULL 时 ring 是容量为 ring_cap 的环形缓冲，head/tail/used 描述
 * 有效区，两段都可能回绕到数组开头。状态按 Src 实例保存，%include
 * 递归时各源文件互不干扰。 */
typedef struct {
    FILE *fp;               /* 非空表示文件源 */
    const char *path;
    int  cur;               /* 已读物理行数 */
    SBuf buf;               /* 文件源复用缓冲（逻辑行内容） */
    char *ring;             /* 环形读缓冲；NULL = 按行读入 */
    size_t ring_cap;
    size_t ring_head;
    size_t ring_tail;
    size_t ring_used;
    const char *const *lines; /* 内存源（宏体或内嵌宏包） */
    const int *line_nums;   /* 内存源逐行行号；NULL 表示统一使用 mem_line */
    const int *def_line_nums; /* 宏体定义处行号（只喂 __?LINE?__，不改诊断） */
    size_t nlines;
    size_t ip;
    int  mem_line;          /* 内存源的默认行号（调用点） */
    const char *file;       /* 诊断文件名 */
    const LexRules *rules;  /* 文件源多行记录组装所用的词法规则 */
} Src;

/* 从逻辑偏移 off 起的一段连续有效字节（至多到环尾或 used 末尾）。 */
static size_t ring_segment(const Src *s, size_t off, const char **p) {
    size_t i = (s->ring_head + off) % s->ring_cap;
    *p = s->ring + i;
    size_t n = s->ring_used - off;
    size_t to_end = s->ring_cap - i;
    return n < to_end ? n : to_end;
}

static bool ring_find_nl(const Src *s, size_t *off_out) {
    size_t off = 0;
    while (off < s->ring_used) {
        const char *p;
        size_t n = ring_segment(s, off, &p);
        const char *q = (const char *)memchr(p, '\n', n);
        if (q) {
            *off_out = off + (size_t)(q - p);
            return true;
        }
        off += n;
    }
    return false;
}

/* 把 [0, off) 追加到 out，并丢掉这段与紧随其后的 '\n'。 */
static void ring_take(Src *s, size_t off, SBuf *out) {
    size_t done = 0;
    while (done < off) {
        const char *p;
        size_t n = ring_segment(s, done, &p);
        size_t want = off - done;
        if (n > want) {
            n = want;
        }
        sbuf_putn(out, p, n);
        done += n;
    }
    size_t drop = off + 1;
    s->ring_head = (s->ring_head + drop) % s->ring_cap;
    s->ring_used -= drop;
    if (s->ring_used == 0) {
        s->ring_tail = s->ring_head;
    }
}

/* 一次 fread 填满空闲区，允许回绕到 0 继续填第二段；不搬移已有字节。 */
static size_t ring_fill(Src *s) {
    size_t free_n = s->ring_cap - s->ring_used;
    if (free_n == 0) {
        return 0;
    }
    size_t first = s->ring_cap - s->ring_tail;
    if (first > free_n) {
        first = free_n;
    }
    size_t n1 = fread(s->ring + s->ring_tail, 1, first, s->fp);
    s->ring_tail = (s->ring_tail + n1) % s->ring_cap;
    s->ring_used += n1;
    if (n1 < first) {
        return n1;
    }
    size_t second = free_n - first;
    if (second == 0) {
        return n1;
    }
    size_t n2 = fread(s->ring + s->ring_tail, 1, second, s->fp);
    s->ring_tail = (s->ring_tail + n2) % s->ring_cap;
    s->ring_used += n2;
    return n1 + n2;
}

/* 环已满仍无换行：容量翻倍，把有效区线性化到新缓冲的 [0, used)。 */
static void ring_grow(Src *s) {
    if (s->ring_cap > (size_t)-1 / 2) {
        diag_oom();
    }
    size_t ncap = s->ring_cap * 2;
    char *nd = (char *)malloc(ncap);
    if (!nd) {
        diag_oom();
    }
    size_t done = 0;
    while (done < s->ring_used) {
        const char *p;
        size_t n = ring_segment(s, done, &p);
        size_t want = s->ring_used - done;
        if (n > want) {
            n = want;
        }
        memcpy(nd + done, p, n);
        done += n;
    }
    free(s->ring);
    s->ring = nd;
    s->ring_cap = ncap;
    s->ring_head = 0;
    s->ring_tail = s->ring_used % ncap;
}

/* 默认按行路径：与 ADR-0096 之前逐字节一致。 */
static bool read_logical_line_line(Src *s, int *start) {
    FILE *fp = s->fp;
    SBuf *out = &s->buf;
    int *cur = &s->cur;
    out->len = 0;
    if (out->data) {
        out->data[0] = '\0';
    }
    *start = *cur + 1;

    char buf[4096];
    bool first = true;

    for (;;) {
        bool eof = false;
        for (;;) {
            if (!fgets(buf, sizeof buf, fp)) {
                eof = true;
                break;
            }
            size_t l = strlen(buf);
            sbuf_putn(out, buf, l);
            if (l > 0 && buf[l - 1] == '\n') {
                break;
            }
        }
        (*cur)++;

        while (out->len > 0 &&
               (out->data[out->len - 1] == '\n' ||
                out->data[out->len - 1] == '\r')) {
            out->data[--out->len] = '\0';
        }

        if (eof) {
            if (first && out->len == 0) {
                return false;
            }
            return true;
        }

        if (out->len > 0 && out->data[out->len - 1] == '\\') {
            out->data[--out->len] = '\0';
            first = false;
            continue;
        }
        return true;
    }
}

/* 环形流路径：语义与按行路径相同，物理行计数、剥 \r、续行与 EOF 一致。 */
static bool read_logical_line_stream(Src *s, int *start) {
    SBuf *out = &s->buf;
    out->len = 0;
    if (out->data) {
        out->data[0] = '\0';
    }
    *start = s->cur + 1;
    bool first = true;

    for (;;) {
        size_t nl = 0;
        if (ring_find_nl(s, &nl)) {
            ring_take(s, nl, out); /* '\n' 本身不入 out，与剥尾效果相同 */
            s->cur++;
            while (out->len > 0 &&
                   (out->data[out->len - 1] == '\n' ||
                    out->data[out->len - 1] == '\r')) {
                out->data[--out->len] = '\0';
            }
            if (out->len > 0 && out->data[out->len - 1] == '\\') {
                out->data[--out->len] = '\0';
                first = false;
                continue;
            }
            return true;
        }
        if (s->ring_used == s->ring_cap) {
            ring_grow(s);
        }
        if (ring_fill(s) == 0) {
            if (first && s->ring_used == 0) {
                return false;
            }
            size_t done = 0;
            while (done < s->ring_used) {
                const char *p;
                size_t n = ring_segment(s, done, &p);
                sbuf_putn(out, p, n);
                done += n;
            }
            s->ring_head = 0;
            s->ring_tail = 0;
            s->ring_used = 0;
            while (out->len > 0 &&
                   (out->data[out->len - 1] == '\n' ||
                    out->data[out->len - 1] == '\r')) {
                out->data[--out->len] = '\0';
            }
            return true;
        }
    }
}

/* 读取一个逻辑行（以 \ 结尾的物理行续接）。
 * *start 返回逻辑行起始行号；返回 false 表示 EOF。 */
static bool read_logical_line(Src *s, int *start) {
    return s->ring ? read_logical_line_stream(s, start)
                   : read_logical_line_line(s, start);
}

/* ================================================================
 * 多行宏执行引擎
 * ================================================================ */

static void src_init_file(Src *s, FILE *fp, const char *path,
                          const LexRules *rules, int read_buffer) {
    memset(s, 0, sizeof *s);
    s->fp = fp;
    s->path = path;
    s->file = path;
    s->rules = rules;
    sbuf_init(&s->buf);
    if (read_buffer > 0) {
        s->ring = (char *)malloc((size_t)read_buffer);
        if (!s->ring) {
            diag_oom();
        }
        s->ring_cap = (size_t)read_buffer;
    }
}

static void src_init_lines(Src *s, const char *const *lines, const int *line_nums,
                           size_t n, int line, const char *file) {
    memset(s, 0, sizeof *s);
    s->lines = lines;
    s->line_nums = line_nums;
    s->nlines = n;
    s->mem_line = line;
    s->file = file;
}

static void src_destroy(Src *s) {
    if (s->fp) {
        sbuf_free(&s->buf);
        free(s->ring);
    }
}

static bool src_next(Src *s, int *line_no, char **out) {
    if (s->fp) {
        int start = 0;
        if (!read_logical_line(s, &start)) {
            return false;
        }
        SBuf rec;
        sbuf_init(&rec);
        sbuf_putn(&rec, s->buf.data ? s->buf.data : "", s->buf.len);

        /* 逐字符探询：块注释跨行时把后续逻辑行并入同一记录 */
        TokVec probe;
        tv_init(&probe);
        LexState st;
        memset(&st, 0, sizeof st);
        bool complete = lexer_feed(&st, s->rules, s->path, start,
                                   rec.data ? rec.data : "", true, &probe);
        while (!complete) {
            int nstart = 0;
            if (!read_logical_line(s, &nstart)) {
                break; /* EOF：交给上层报告未闭合块注释 */
            }
            sbuf_putc(&rec, '\n');
            sbuf_putn(&rec, s->buf.data ? s->buf.data : "", s->buf.len);
            complete = lexer_feed(&st, s->rules, s->path, nstart,
                                  s->buf.data ? s->buf.data : "", true,
                                  &probe);
        }
        tv_free(&probe);
        *line_no = start;
        *out = str_dup(rec.data ? rec.data : "");
        sbuf_free(&rec);
        return true;
    }
    if (s->ip >= s->nlines) {
        return false;
    }
    *line_no = s->line_nums ? s->line_nums[s->ip] : s->mem_line;
    *out = str_dup(s->lines[s->ip++]);
    return true;
}

/* 捕获到匹配的结束指令（支持同名嵌套），不包含结束行本身。
 * opens 中的任一指令名都按同层开启处理。
 * EOF 时报告未闭合并返回 false。 */
static bool capture_block(PP *pp, Src *src, const char *file, int line,
                          const char *const *opens, size_t n_opens,
                          const char *close, StrVec *out) {
    int depth = 1;
    for (;;) {
        int ln = 0;
        char *text = NULL;
        if (!src_next(src, &ln, &text)) {
            diag_error_c("PP021", file, line,
                         "unterminated %%%s block (missing %%%s)",
                         opens[0], close);
            return false;
        }
        TokVec tv;
        pp_lex(pp, file, ln, text, true, &tv);
        size_t sig = tv_first_significant(&tv);
        bool is_open = false;
        if (sig < tv.n && tv.v[sig].kind == TK_MREF) {
            for (size_t k = 0; k < n_opens; k++) {
                if (strcasecmp(tv.v[sig].text, opens[k]) == 0) {
                    is_open = true;
                    break;
                }
            }
        }
        bool is_close = sig < tv.n && tv.v[sig].kind == TK_MREF &&
                        strcasecmp(tv.v[sig].text, close) == 0;
        tv_free(&tv);
        if (is_open) {
            depth++;
        }
        if (is_close) {
            depth--;
            if (depth == 0) {
                free(text);
                return true;
            }
        }
        strvec_push(out, text, ln);
    }
}

static void arglist_push(ArgList *out, TokVec *cur, size_t *cap) {
    if (out->n == *cap) {
        size_t ncap = *cap ? *cap * 2 : 4;
        TokVec *nv = (TokVec *)realloc(out->v, ncap * sizeof(TokVec));
        if (!nv) {
            diag_oom();
        }
        out->v = nv;
        *cap = ncap;
    }
    out->v[out->n++] = *cur;
}

/* 追加一个实参副本；src 为 NULL 时追加空实参 */
static void arglist_append(ArgList *out, const TokVec *src) {
    TokVec *nv = (TokVec *)realloc(out->v, (out->n + 1) * sizeof(TokVec));
    if (!nv) {
        diag_oom();
    }
    out->v = nv;
    if (src) {
        tv_clone(&out->v[out->n], src);
    } else {
        tv_init(&out->v[out->n]);
    }
    out->n++;
}

/* 多行宏调用的实参切分：顶层逗号分隔；()/[] 内的逗号不切分，
 * 花括号用于分组并剥离（与单行宏调用一致）。 */
static void split_args(const TokVec *tv, size_t begin, size_t end,
                       ArgList *out) {
    out->v = NULL;
    out->n = 0;
    size_t cap = 0;
    if (begin >= end) {
        return;
    }

    TokVec cur;
    tv_init(&cur);
    int depth = 0;
    int brace = 0;
    bool pending_space = false;
    for (size_t i = begin; i < end; i++) {
        const Tok *t = &tv->v[i];
        if (tok_is_comment(t)) {
            /* 注释视为空白 */
            pending_space = true;
            continue;
        }
        if (t->kind == TK_PUNCT) {
            if (strcmp(t->text, "(") == 0 || strcmp(t->text, "[") == 0) {
                depth++;
            } else if (strcmp(t->text, ")") == 0 ||
                       strcmp(t->text, "]") == 0) {
                if (depth > 0) {
                    depth--;
                }
            } else if (strcmp(t->text, "{") == 0) {
                brace++;
                pending_space = false;
                continue;
            } else if (strcmp(t->text, "}") == 0 && brace > 0) {
                brace--;
                pending_space = false;
                continue;
            } else if (strcmp(t->text, ",") == 0 && depth == 0 &&
                       brace == 0) {
                arglist_push(out, &cur, &cap);
                tv_init(&cur);
                pending_space = false;
                continue;
            }
        }
        Tok c = tok_clone(t);
        if (pending_space && c.sp_before == 0) {
            c.sp_before = 1;
            c.sp_count = 1;
        }
        pending_space = false;
        tv_push(&cur, c);
    }
    arglist_push(out, &cur, &cap);
}

/* ---------------- 字符串宏指令 ---------------- */

/* 取指令的宏名参数；失败时报错并返回 false */
static bool str_cmd_name(const char *dname, TokVec *tv, const char *file,
                         const char **name, int *line) {
    *line = tv->v[0].line;
    if (tv->n < 2 || tv->v[1].kind != TK_IDENT) {
        diag_error_c("PP008", file, *line, "%%%s requires a macro name", dname);
        return false;
    }
    *name = tv->v[1].text;
    return true;
}

/* 展开 [begin,end) 后要求恰好一个字符串常量，并解码其内容 */
static bool str_arg_content(PP *pp, const char *file, TokVec *tv, size_t begin,
                            size_t end, const char *dname, char **data,
                            size_t *len) {
    TokVec sub;
    tv_slice(tv, begin, end, &sub);
    tv_strip_comments(&sub);
    bool ok = pp_expand(pp, file, &sub, 0);
    if (ok && (sub.n != 1 || sub.v[0].kind != TK_STRING)) {
        diag_error_c_at("PP056", file, tv->v[0].line, tv_col(tv, 0),
                        "%%%s expects a string constant", dname);
        ok = false;
    }
    if (ok) {
        *data = string_decode(file, &sub.v[0], len);
        if (!*data) {
            ok = false;
        }
    }
    tv_free(&sub);
    return ok;
}

/* %defstr / %idefstr NAME tokens...：定义展开为字符串常量的宏 */
static void handle_defstr(PP *pp, const char *file, TokVec *tv, bool icase) {
    const char *name = NULL;
    int line = 0;
    if (!str_cmd_name("defstr", tv, file, &name, &line)) {
        return;
    }
    size_t end = arg_end(tv);
    TokVec sub;
    tv_slice(tv, 2, end, &sub);
    for (size_t i = 0; i < sub.n; i++) {
        if (sub.v[i].kind == TK_MREF &&
            strcasecmp(sub.v[i].text, "dnl") == 0) {
            tv_remove(&sub, i, sub.n - i);
            break;
        }
    }
    if (!pp_expand(pp, file, &sub, 0)) {
        tv_free(&sub);
        return;
    }
    SBuf content;
    sbuf_init(&content);
    stringize_tokens(&sub, pp->prefix, &content);
    tv_free(&sub);
    define_str_macro(pp, file, line, name,
                     content.data ? content.data : "", content.len, icase);
    sbuf_free(&content);
}

/* %deftok / %ideftok NAME string：定义展开为记号序列的宏 */
static void handle_deftok(PP *pp, const char *file, TokVec *tv, bool icase) {
    const char *name = NULL;
    int line = 0;
    if (!str_cmd_name("deftok", tv, file, &name, &line)) {
        return;
    }
    size_t end = arg_end(tv);
    char *data = NULL;
    size_t len = 0;
    if (!str_arg_content(pp, file, tv, 2, end, "deftok", &data, &len)) {
        return;
    }
    TokVec body;
    if (!pp_lex(pp, file, line, data, false, &body)) {
        tv_free(&body);
        free(data);
        return;
    }
    free(data);
    /* 注释不进入记号流；%dnl 截断其后内容 */
    tv_strip_comments(&body);
    for (size_t i = 0; i < body.n; i++) {
        if (body.v[i].kind == TK_MREF &&
            strcasecmp(body.v[i].text, "dnl") == 0) {
            tv_remove(&body, i, body.n - i);
            break;
        }
    }
    Macro *m = macro_new(name, MK_LAZY, icase, 0);
    tv_free(&m->body);
    m->body = body;
    /* 单行宏重定义静默替换：与 NASM 一致（ADR-0040 D2）。 */
    ms_put(pp->macros, m);
}

/* %strcat NAME str1[, str2...]：连接字符串常量。
 * 逗号可选——NASM 的写法里 `%strcat s "ab" "cd"` 与 `... "ab", "cd"`
 * 都是两个参数，所以每个逗号段内**每个字符串记号各算一个参数**。 */
static void handle_strcat(PP *pp, const char *file, TokVec *tv) {
    const char *name = NULL;
    int line = 0;
    if (!str_cmd_name("strcat", tv, file, &name, &line)) {
        return;
    }
    size_t end = arg_end(tv);
    ArgList args;
    split_args(tv, 2, end, &args);
    if (args.n == 0) {
        diag_error_c("PP057", file, line,
                     "%%strcat expects at least one string constant");
        args_free(&args);
        return;
    }

    SBuf cat;
    sbuf_init(&cat);
    bool ok = true;
    size_t narg = 0;
    for (size_t k = 0; k < args.n && ok; k++) {
        if (!pp_expand(pp, file, &args.v[k], 0)) {
            ok = false;
            break;
        }
        for (size_t j = 0; j < args.v[k].n; j++) {
            narg++;
            if (args.v[k].v[j].kind != TK_STRING) {
                diag_error_c("PP058", file, line,
                             "%%strcat argument %lu is not a string constant",
                             (unsigned long)narg);
                ok = false;
                break;
            }
            size_t len = 0;
            char *d = string_decode(file, &args.v[k].v[j], &len);
            if (!d) {
                ok = false;
                break;
            }
            sbuf_putn(&cat, d, len);
            free(d);
        }
    }
    if (ok && narg == 0) {
        diag_error_c("PP057", file, line,
                     "%%strcat expects at least one string constant");
        ok = false;
    }
    if (ok) {
        define_str_macro(pp, file, line, name,
                         cat.data ? cat.data : "", cat.len, false);
    }
    sbuf_free(&cat);
    args_free(&args);
}

/* %strlen NAME string：定义展开为字符串字节长度的宏 */
static void handle_strlen(PP *pp, const char *file, TokVec *tv) {
    const char *name = NULL;
    int line = 0;
    if (!str_cmd_name("strlen", tv, file, &name, &line)) {
        return;
    }
    size_t end = arg_end(tv);
    char *data = NULL;
    size_t len = 0;
    if (!str_arg_content(pp, file, tv, 2, end, "strlen", &data, &len)) {
        return;
    }
    free(data);
    Macro *m = macro_new(name, MK_NUM, false, 0);
    m->value = (int64_t)len;
    /* 单行宏重定义静默替换：与 NASM 一致（ADR-0040 D2）。 */
    ms_put(pp->macros, m);
}

/* 取 [begin, end) 前段的「一个表达式」：原子与运算符交替，遇到相邻的第二个
 * 原子就停。NASM 的 evaluate() 同样在拿不出下一个运算符时停下，所以
 * `%substr s "abcdef" 2 3` 的 `3` 被忽略（实测）。 */
static size_t expr_field_end(const TokVec *tv, size_t begin, size_t end) {
    size_t k = begin;
    bool atom = false;
    while (k < end) {
        const Tok *t = &tv->v[k];
        if (t->kind == TK_NUMBER || t->kind == TK_IDENT || t->kind == TK_MREF) {
            if (atom) {
                break;
            }
            atom = true;
            k++;
        } else if (t->kind == TK_PUNCT && strcmp(t->text, ",") != 0) {
            atom = false;
            k++;
        } else {
            break;
        }
    }
    return k;
}

/* 单个记号展开成字符串常量并解码（%substr 的第一个参数只占一个记号） */
static bool str_tok_content(PP *pp, const char *file, const Tok *tok,
                            char **data, size_t *len, const char *dname,
                            int line) {
    TokVec one;
    tv_init(&one);
    tv_push(&one, tok_clone(tok));
    bool ok = pp_expand(pp, file, &one, 0);
    if (ok && (one.n != 1 || one.v[0].kind != TK_STRING)) {
        diag_error_c("PP060", file, line, "%%%s expects a string constant",
                     dname);
        ok = false;
    }
    if (ok) {
        *data = string_decode(file, &one.v[0], len);
        if (!*data) {
            ok = false;
        }
    }
    tv_free(&one);
    return ok;
}

/* %substr NAME string, start[, length]：1 起始。
 *
 * 判据是 nasm 3.02 实测，不是「看起来合理」：
 *  - 逗号可选（`%substr s "abcdef" 2,3` 等价于 `..., 2, 3`），但**长度必须
 *    跟在逗号后**——`"abcdef" 2 3` 的 `3` 被忽略，得到 start 2、长度缺省；
 *  - start ≤ 0 一律当 1（不报错）；
 *  - start 越过串尾 → 空串（不报错，只告警）；
 *  - 缺省长度 = 1（不是「到末尾」）；
 *  - 负长度 = 到「末尾往前 |n|-1 个字符」为止，即末位下标 len + n（0 基）。 */
static void handle_substr(PP *pp, const char *file, TokVec *tv) {
    const char *name = NULL;
    int line = 0;
    if (!str_cmd_name("substr", tv, file, &name, &line)) {
        return;
    }
    size_t end = arg_end(tv);
    if (end <= 2) {
        diag_error_c("PP059", file, line,
                     "%%substr requires a string and a start index");
        return;
    }

    size_t i = 2;
    char *data = NULL;
    size_t len = 0;
    int64_t start = 0;
    int64_t count = 0;
    bool has_count = false;
    bool ok = str_tok_content(pp, file, &tv->v[i], &data, &len, "substr", line);
    i++;

    if (ok && i < end && tv->v[i].kind == TK_PUNCT &&
        strcmp(tv->v[i].text, ",") == 0) {
        i++;
    }
    if (ok) {
        size_t se = expr_field_end(tv, i, end);
        if (se == i) {
            diag_error_c("PP061", file, line,
                         "%%substr expects a start expression");
            ok = false;
        } else if (!expr_eval(tv, i, se, &start, file)) {
            ok = false;
        }
        i = se;
    }
    if (ok && i < end && tv->v[i].kind == TK_PUNCT &&
        strcmp(tv->v[i].text, ",") == 0) {
        i++;
        size_t le = expr_field_end(tv, i, end);
        if (le == i) {
            diag_error_c("PP062", file, line,
                         "%%substr expects a length expression");
            ok = false;
        } else if (!expr_eval(tv, i, le, &count, file)) {
            ok = false;
        } else {
            has_count = true;
        }
    }

    if (ok) {
        int64_t idx = 0;
        if (start > 0) {
            idx = start - 1;
        } else if (start == 0) {
            diag_warn_c("PP063", file, line,
                        "%%substr start index 0 is treated as 1");
        }
        if (idx >= (int64_t)len) {
            if (start > 0) {
                diag_warn_c("PP064", file, line,
                            "%%substr start index %lld is past the end of the "
                            "string (%lu byte(s))",
                            (long long)start, (unsigned long)len);
            }
            define_str_macro(pp, file, line, name, "", 0, false);
        } else {
            int64_t cnt;
            if (has_count) {
                if (count < 0) {
                    /* 末位下标 = len + count（0 基） */
                    cnt = (int64_t)len + count - idx + 1;
                    if (cnt < 0) {
                        diag_warn_c("PP065", file, line,
                                    "negative length in %%substr leaves an "
                                    "empty result");
                        cnt = 0;
                    }
                } else {
                    cnt = count;
                    if (cnt > (int64_t)len - idx) {
                        cnt = (int64_t)len - idx;
                    }
                }
            } else {
                cnt = 1;
            }
            define_str_macro(pp, file, line, name, data + idx, (size_t)cnt,
                             false);
        }
    }
    free(data);
}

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

typedef bool (*PpFn)(PP *pp, const char *file, TokVec *tv, size_t pos,
                     size_t end, const Tok *call, ArgList *args, int depth,
                     TokVec *out);

struct PpFuncEntry {
    const char *name;   /* 不含 '%'，大小写不敏感 */
    bool        is_cond; /* 取 CondArg 求值器 */
    CondArg     cond;
    bool        negate; /* 仅 is_cond && cond == CA_EXPR（%isn） */
    PpFn        fn;     /* is_cond 为 false 时用 */
};

/* 追加一个记号：首个记号继承被替换的 `%name` 的空白，其余置零，
 * 否则多记号输出会被渲染成 `5 , 6` 而不是 `5,6`。 */
static void pf_take(TokVec *out, TokKind kind, char *text, const Tok *at) {
    Tok t = {0};
    t.kind = kind;
    t.text = text;
    t.line = at->line;
    t.col = at->col;
    if (out->n == 0) {
        t.sp_before = at->sp_before;
        t.sp_count = at->sp_count;
        t.ws = at->ws ? str_dup(at->ws) : NULL;
    }
    tv_push(out, t);
}

static void pf_push(TokVec *out, TokKind kind, const char *text,
                    const Tok *at) {
    pf_take(out, kind, str_dup(text), at);
}

static void pf_num(TokVec *out, int64_t v, const Tok *at) {
    char buf[32];
    snprintf(buf, sizeof buf, "%lld", (long long)v);
    pf_push(out, TK_NUMBER, buf, at);
}

static void pf_unum(TokVec *out, uint64_t v, const Tok *at) {
    char buf[32];
    snprintf(buf, sizeof buf, "%llu", (unsigned long long)v);
    pf_push(out, TK_NUMBER, buf, at);
}

static void pf_str(TokVec *out, const char *data, size_t len, const Tok *at) {
    pf_take(out, TK_STRING, string_encode(data, len), at);
}

static void pf_comma(TokVec *out, const Tok *at) {
    pf_push(out, TK_PUNCT, ",", at);
}

/* 把自 `from` 起追加的**第一个**记号的空白改回被替换的 `%name` 的空白。
 * 选中的实参自带 `sp_before = 0`（紧跟逗号），直接拼上去会得到 `db20`。 */
static void pf_fix_lead(TokVec *out, size_t from, const Tok *at) {
    if (out->n == from) {
        return;
    }
    Tok *t = &out->v[from];
    t->sp_before = at->sp_before;
    t->sp_count = at->sp_count;
    free(t->ws);
    t->ws = at->ws ? str_dup(at->ws) : NULL;
}

/* 空展开：把被替换的 `%name(...)` 的前导空白转交给紧随其后的记号。
 * 否则 `db %sel(0,x), 3` 会渲染成 `db, 3` —— nasm 3.02 给的是 `db , 3`
 * （ADR-0077 实测）。多空格不保留：nasm 的输出本来就折叠成单个空格。 */
static void pf_fix_lead_empty(TokVec *tv, size_t pos, int sp_before) {
    if (pos >= tv->n) {
        return;
    }
    Tok *t = &tv->v[pos];
    t->sp_before = sp_before ? 1 : 0;
    t->sp_count = t->sp_before;
    free(t->ws);
    t->ws = NULL;
}

/* 求值一个实参：先展开再按 int64 求值 */
static bool pf_arg_value(PP *pp, const char *file, TokVec *arg, int depth,
                         int64_t *out) {
    TokVec sub;
    tv_clone(&sub, arg);
    tv_strip_comments(&sub);
    bool ok = pp_expand(pp, file, &sub, depth + 1);
    if (ok) {
        ok = expr_eval(&sub, 0, sub.n, out, file);
    }
    tv_free(&sub);
    return ok;
}

/* 取实参的字节序列。带引号的串按 ADR-0069 解码；其它记号串按文本
 * 字符串化（实测 `%strlen(12)`=2、`%ord(65)`=54 都是这个口径）。 */
static char *pf_arg_text(PP *pp, const char *file, TokVec *arg, int depth,
                         size_t *len, const char *fname, int line,
                         bool must_be_string) {
    TokVec sub;
    tv_clone(&sub, arg);
    tv_strip_comments(&sub);
    if (!pp_expand(pp, file, &sub, depth + 1)) {
        tv_free(&sub);
        return NULL;
    }
    char *data = NULL;
    *len = 0;
    if (sub.n == 1 && sub.v[0].kind == TK_STRING) {
        data = string_decode(file, &sub.v[0], len);
    } else if (must_be_string) {
        diag_error_c_at("PP080", file, line, sub.n > 0 ? sub.v[0].col : 1,
                        "%%%s expects a quoted string", fname);
    } else {
        SBuf b;
        sbuf_init(&b);
        stringize_tokens(&sub, pp->prefix, &b);
        *len = b.len;
        data = sbuf_steal(&b);
    }
    tv_free(&sub);
    return data;
}

/* 实参个数校验 */
static bool pf_arity(PP *pp, const char *file, const Tok *call, size_t got,
                     size_t lo, size_t hi) {
    (void)pp;
    if (got >= lo && got <= hi) {
        return true;
    }
    if (lo == hi) {
        diag_error_c_at("PP079", file, call->line, call->col,
                        "%%%s expects %lu argument(s), got %lu", call->text,
                        (unsigned long)lo, (unsigned long)got);
    } else {
        diag_error_c_at("PP079", file, call->line, call->col,
                        "%%%s expects %lu-%lu argument(s), got %lu",
                        call->text, (unsigned long)lo, (unsigned long)hi,
                        (unsigned long)got);
    }
    return false;
}

/* 把一个实参见展开后追加到 out（%sel/%cond/%selbits 的公共尾巴） */
static bool pf_pick(PP *pp, const char *file, TokVec *arg, int depth,
                    const Tok *call, TokVec *out) {
    TokVec sub;
    tv_clone(&sub, arg);
    if (!pp_expand(pp, file, &sub, depth + 1)) {
        tv_free(&sub);
        return false;
    }
    size_t from = out->n;
    for (size_t k = 0; k < sub.n; k++) {
        tv_push(out, tok_clone(&sub.v[k]));
    }
    pf_fix_lead(out, from, call);
    tv_free(&sub);
    return true;
}

/* ---------------- 数值族 ---------------- */

static bool pf_abs(PP *pp, const char *file, TokVec *tv, size_t pos, size_t end,
                   const Tok *call, ArgList *args, int depth, TokVec *out) {
    (void)tv;
    (void)pos;
    (void)end;
    if (!pf_arity(pp, file, call, args->n, 1, 1)) {
        return false;
    }
    int64_t v = 0;
    if (!pf_arg_value(pp, file, &args->v[0], depth, &v)) {
        return false;
    }
    /* 恒为单个无符号十进制记号：INT64_MIN 也不能带负号（实测） */
    uint64_t m = v < 0 ? (uint64_t)(-(v + 1)) + 1 : (uint64_t)v;
    pf_unum(out, m, call);
    return true;
}

static bool pf_eval(PP *pp, const char *file, TokVec *tv, size_t pos,
                    size_t end, const Tok *call, ArgList *args, int depth,
                    TokVec *out) {
    (void)tv;
    (void)pos;
    (void)end;
    if (args->n == 0) {
        return pf_arity(pp, file, call, 0, 1, (size_t)-1);
    }
    for (size_t k = 0; k < args->n; k++) {
        int64_t v = 0;
        if (!pf_arg_value(pp, file, &args->v[k], depth, &v)) {
            return false;
        }
        if (k > 0) {
            pf_comma(out, call);
        }
        pf_num(out, v, call);
    }
    return true;
}

static bool pf_hex(PP *pp, const char *file, TokVec *tv, size_t pos, size_t end,
                   const Tok *call, ArgList *args, int depth, TokVec *out) {
    (void)tv;
    (void)pos;
    (void)end;
    if (!pf_arity(pp, file, call, args->n, 1, 1)) {
        return false;
    }
    int64_t v = 0;
    if (!pf_arg_value(pp, file, &args->v[0], depth, &v)) {
        return false;
    }
    char buf[24];
    snprintf(buf, sizeof buf, "0x%llx", (unsigned long long)(uint64_t)v);
    pf_push(out, TK_NUMBER, buf, call);
    return true;
}

/* %count()：实参**不展开**，只有 `%[...]` 间接引用先解决（实测：
 * %count(%count(1,2,3)) 是 1，%count(%[L]) 是 3）。故这里吃原始记号跨度，
 * 不走 parse_args。 */
static bool pf_count(PP *pp, const char *file, TokVec *tv, size_t pos,
                     size_t end, const Tok *call, ArgList *args, int depth,
                     TokVec *out) {
    (void)args;
    TokVec span;
    tv_init(&span);
    for (size_t k = pos + 2; k + 1 < end; k++) {
        tv_push(&span, tok_clone(&tv->v[k]));
    }
    for (size_t k = 0; k < span.n;) {
        if (span.v[k].kind == TK_LITPCT && strcmp(span.v[k].text, "%") == 0 &&
            k + 1 < span.n && span.v[k + 1].kind == TK_PUNCT &&
            strcmp(span.v[k + 1].text, "[") == 0 &&
            !span.v[k + 1].sp_before) {
            if (!handle_mref_bracket(pp, file, &span, &k, depth + 1)) {
                tv_free(&span);
                return false;
            }
            continue;
        }
        k++;
    }
    size_t count = 1;
    int paren = 0;
    int brace = 0;
    for (size_t k = 0; k < span.n; k++) {
        const Tok *t = &span.v[k];
        if (t->kind != TK_PUNCT) {
            continue;
        }
        if (strcmp(t->text, "(") == 0) {
            paren++;
        } else if (strcmp(t->text, ")") == 0) {
            if (paren > 0) {
                paren--;
            }
        } else if (strcmp(t->text, "{") == 0) {
            brace++;
        } else if (strcmp(t->text, "}") == 0) {
            if (brace > 0) {
                brace--;
            }
        } else if (strcmp(t->text, ",") == 0 && paren == 0 && brace == 0) {
            count++;
        }
    }
    tv_free(&span);
    pf_num(out, (int64_t)count, call);
    return true;
}

/* %find()/%findi()：0 或 1 基位置（不计被查找的第一个实参），命中即停 */
static bool pf_find(PP *pp, const char *file, TokVec *tv, size_t pos,
                    size_t end, const Tok *call, ArgList *args, int depth,
                    TokVec *out, bool icase) {
    (void)tv;
    (void)pos;
    (void)end;
    if (args->n == 0) {
        return pf_arity(pp, file, call, 0, 1, (size_t)-1);
    }
    TokVec needle;
    tv_clone(&needle, &args->v[0]);
    if (!pp_expand(pp, file, &needle, depth + 1)) {
        tv_free(&needle);
        return false;
    }
    int64_t hit = 0;
    for (size_t k = 1; k < args->n; k++) {
        TokVec cand;
        tv_clone(&cand, &args->v[k]);
        bool ok = pp_expand(pp, file, &cand, depth + 1);
        bool eq = ok && tokvs_equal(&needle, &cand, icase);
        tv_free(&cand);
        if (!ok) {
            tv_free(&needle);
            return false;
        }
        if (eq) {
            hit = (int64_t)k;
            break; /* 命中之后不再展开后续实参 */
        }
    }
    tv_free(&needle);
    pf_num(out, hit, call);
    return true;
}

static bool pf_find_cs(PP *pp, const char *file, TokVec *tv, size_t pos,
                       size_t end, const Tok *call, ArgList *args, int depth,
                       TokVec *out) {
    return pf_find(pp, file, tv, pos, end, call, args, depth, out, false);
}

static bool pf_findi(PP *pp, const char *file, TokVec *tv, size_t pos,
                     size_t end, const Tok *call, ArgList *args, int depth,
                     TokVec *out) {
    return pf_find(pp, file, tv, pos, end, call, args, depth, out, true);
}

static bool pf_strlen(PP *pp, const char *file, TokVec *tv, size_t pos,
                      size_t end, const Tok *call, ArgList *args, int depth,
                      TokVec *out) {
    (void)tv;
    (void)pos;
    (void)end;
    if (!pf_arity(pp, file, call, args->n, 1, 1)) {
        return false;
    }
    size_t len = 0;
    char *data = pf_arg_text(pp, file, &args->v[0], depth, &len, call->text,
                             call->line, false);
    if (!data) {
        return false;
    }
    free(data);
    pf_num(out, (int64_t)len, call);
    return true;
}

/* %ord(str[, index[, length]])：1 基索引，**缺省长度 1**（与 %substr 相反）。
 * 负长度口径与 %substr 同一份：末位下标 = len + n。 */
static bool pf_ord(PP *pp, const char *file, TokVec *tv, size_t pos, size_t end,
                   const Tok *call, ArgList *args, int depth, TokVec *out) {
    (void)tv;
    (void)pos;
    (void)end;
    if (!pf_arity(pp, file, call, args->n, 1, 3)) {
        return false;
    }
    size_t len = 0;
    char *data = pf_arg_text(pp, file, &args->v[0], depth, &len, call->text,
                             call->line, false);
    if (!data) {
        return false;
    }
    int64_t start = 1;
    int64_t count = 1;
    bool ok = true;
    if (args->n >= 2) {
        ok = pf_arg_value(pp, file, &args->v[1], depth, &start);
    }
    if (ok && args->n >= 3) {
        ok = pf_arg_value(pp, file, &args->v[2], depth, &count);
    }
    if (!ok) {
        free(data);
        return false;
    }
    int64_t idx = start > 1 ? start - 1 : 0; /* start ≤ 0 当 1 */
    int64_t stop;
    if (count < 0) {
        stop = (int64_t)len + count + 1;
    } else {
        stop = idx + count;
    }
    if (stop > (int64_t)len) {
        stop = (int64_t)len;
    }
    if (idx > (int64_t)len) {
        idx = (int64_t)len;
    }
    if (stop > idx) {
        for (int64_t k = idx; k < stop; k++) {
            if (k > idx) {
                pf_comma(out, call);
            }
            pf_num(out, (int64_t)(unsigned char)data[k], call);
        }
    }
    free(data);
    return true;
}

/* ---------------- 字符串族 ---------------- */

static bool pf_substr(PP *pp, const char *file, TokVec *tv, size_t pos,
                      size_t end, const Tok *call, ArgList *args, int depth,
                      TokVec *out) {
    (void)tv;
    (void)pos;
    (void)end;
    /* 函数版缺省长度 -1（到串尾），指令版缺省 1——两套口径并存（ADR-0077 D5） */
    if (!pf_arity(pp, file, call, args->n, 2, 3)) {
        return false;
    }
    size_t len = 0;
    char *data = pf_arg_text(pp, file, &args->v[0], depth, &len, call->text,
                             call->line, false);
    if (!data) {
        return false;
    }
    int64_t start = 1;
    int64_t count = -1;
    bool ok = pf_arg_value(pp, file, &args->v[1], depth, &start);
    if (ok && args->n >= 3) {
        ok = pf_arg_value(pp, file, &args->v[2], depth, &count);
    }
    if (!ok) {
        free(data);
        return false;
    }
    int64_t idx = start > 1 ? start - 1 : 0;
    int64_t stop;
    if (count < 0) {
        stop = (int64_t)len + count + 1;
    } else {
        stop = idx + count;
    }
    if (stop > (int64_t)len) {
        stop = (int64_t)len;
    }
    if (idx > (int64_t)len) {
        idx = (int64_t)len;
    }
    size_t n = stop > idx ? (size_t)(stop - idx) : 0;
    pf_str(out, data + idx, n, call);
    free(data);
    return true;
}

static bool pf_strcat(PP *pp, const char *file, TokVec *tv, size_t pos,
                      size_t end, const Tok *call, ArgList *args, int depth,
                      TokVec *out) {
    (void)tv;
    (void)pos;
    (void)end;
    SBuf b;
    sbuf_init(&b);
    for (size_t k = 0; k < args->n; k++) {
        size_t n = 0;
        char *d = pf_arg_text(pp, file, &args->v[k], depth, &n, call->text,
                              call->line, false);
        if (!d) {
            sbuf_free(&b);
            return false;
        }
        if (n > 0) {
            sbuf_putn(&b, d, n);
        }
        free(d);
    }
    pf_str(out, b.data ? b.data : "", b.len, call);
    sbuf_free(&b);
    return true;
}

static int pf_hexval(char c) {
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

/* %hs2b()：实参依次拼接后解码；非十六进制字符终止当前字节，
 * 单个 nibble 也成字节（实测 `"4 05"` → 04 05）。 */
static bool pf_hs2b(PP *pp, const char *file, TokVec *tv, size_t pos,
                    size_t end, const Tok *call, ArgList *args, int depth,
                    TokVec *out) {
    (void)tv;
    (void)pos;
    (void)end;
    unsigned char *bytes = NULL;
    size_t n = 0;
    size_t cap = 0;
    unsigned cur = 0;
    int nib = 0;
    for (size_t k = 0; k < args->n; k++) {
        size_t len = 0;
        char *d = pf_arg_text(pp, file, &args->v[k], depth, &len, call->text,
                              call->line, false);
        if (!d) {
            free(bytes);
            return false;
        }
        for (size_t i = 0; i < len; i++) {
            int hv = pf_hexval(d[i]);
            if (hv < 0) {
                if (nib > 0) {
                    if (n == cap) {
                        cap = cap ? cap * 2 : 16;
                        unsigned char *nb =
                            (unsigned char *)realloc(bytes, cap);
                        if (!nb) {
                            diag_oom();
                        }
                        bytes = nb;
                    }
                    bytes[n++] = (unsigned char)cur;
                    cur = 0;
                    nib = 0;
                }
                continue;
            }
            cur = (cur << 4) | (unsigned)hv;
            nib++;
            if (nib == 2) {
                if (n == cap) {
                    cap = cap ? cap * 2 : 16;
                    unsigned char *nb = (unsigned char *)realloc(bytes, cap);
                    if (!nb) {
                        diag_oom();
                    }
                    bytes = nb;
                }
                bytes[n++] = (unsigned char)cur;
                cur = 0;
                nib = 0;
            }
        }
        free(d);
    }
    if (nib > 0) {
        if (n == cap) {
            cap = cap ? cap * 2 : 16;
            unsigned char *nb = (unsigned char *)realloc(bytes, cap);
            if (!nb) {
                diag_oom();
            }
            bytes = nb;
        }
        bytes[n++] = (unsigned char)cur;
    }
    pf_str(out, (const char *)bytes, n, call);
    free(bytes);
    return true;
}

/* %b2hs(str[, sep])：每字节两位小写十六进制，分隔符插在字节之间 */
static bool pf_b2hs(PP *pp, const char *file, TokVec *tv, size_t pos,
                    size_t end, const Tok *call, ArgList *args, int depth,
                    TokVec *out) {
    (void)tv;
    (void)pos;
    (void)end;
    if (!pf_arity(pp, file, call, args->n, 1, 2)) {
        return false;
    }
    size_t len = 0;
    char *data = pf_arg_text(pp, file, &args->v[0], depth, &len, call->text,
                             call->line, false);
    if (!data) {
        return false;
    }
    char *sep = NULL;
    size_t seplen = 0;
    if (args->n >= 2) {
        sep = pf_arg_text(pp, file, &args->v[1], depth, &seplen, call->text,
                          call->line, true);
        if (!sep) {
            free(data);
            return false;
        }
    }
    SBuf b;
    sbuf_init(&b);
    static const char hexd[] = "0123456789abcdef";
    for (size_t i = 0; i < len; i++) {
        if (i > 0 && sep && seplen > 0) {
            sbuf_putn(&b, sep, seplen);
        }
        unsigned char c = (unsigned char)data[i];
        sbuf_putc(&b, hexd[c >> 4]);
        sbuf_putc(&b, hexd[c & 15]);
    }
    pf_str(out, b.data ? b.data : "", b.len, call);
    sbuf_free(&b);
    free(sep);
    free(data);
    return true;
}

static bool pf_chr(PP *pp, const char *file, TokVec *tv, size_t pos, size_t end,
                   const Tok *call, ArgList *args, int depth, TokVec *out) {
    (void)tv;
    (void)pos;
    (void)end;
    char *buf = NULL;
    size_t n = 0;
    size_t cap = 0;
    for (size_t k = 0; k < args->n; k++) {
        int64_t v = 0;
        if (!pf_arg_value(pp, file, &args->v[k], depth, &v)) {
            free(buf);
            return false;
        }
        if (n == cap) {
            cap = cap ? cap * 2 : 16;
            char *nb = (char *)realloc(buf, cap);
            if (!nb) {
                diag_oom();
            }
            buf = nb;
        }
        buf[n++] = (char)(unsigned char)(v & 0xFF);
    }
    pf_str(out, buf ? buf : "", n, call);
    free(buf);
    return true;
}

/* %num(value[, digits[, base]])：无符号 64 位编码，位数可补齐/截尾，
 * 进制 2..64（负进制前置 0b/0q/0d/0x）。 */
static bool pf_num_fn(PP *pp, const char *file, TokVec *tv, size_t pos,
                      size_t end, const Tok *call, ArgList *args, int depth,
                      TokVec *out) {
    (void)tv;
    (void)pos;
    (void)end;
    if (!pf_arity(pp, file, call, args->n, 1, 3)) {
        return false;
    }
    int64_t value = 0;
    int64_t digits = -1;
    int64_t base = 10;
    bool ok = pf_arg_value(pp, file, &args->v[0], depth, &value);
    if (ok && args->n >= 2) {
        ok = pf_arg_value(pp, file, &args->v[1], depth, &digits);
    }
    if (ok && args->n >= 3) {
        ok = pf_arg_value(pp, file, &args->v[2], depth, &base);
    }
    if (!ok) {
        return false;
    }
    const char *prefix = "";
    uint64_t b = 10;
    if (base < 0) {
        if (base == -2) {
            b = 2;
            prefix = "0b";
        } else if (base == -8) {
            b = 8;
            prefix = "0q";
        } else if (base == -10) {
            b = 10;
            prefix = "0d";
        } else if (base == -16) {
            b = 16;
            prefix = "0x";
        } else {
            diag_error_c_at("PP081", file, call->line, call->col,
                            "%%num base %lld is not supported (use 2-64 or "
                            "-2/-8/-10/-16)",
                            (long long)base);
            return false;
        }
    } else if (base >= 2 && base <= 64) {
        b = (uint64_t)base;
    } else {
        diag_error_c_at("PP081", file, call->line, call->col,
                        "%%num base %lld is out of range (2-64)", (long long)base);
        return false;
    }
    if (digits > 255) {
        diag_error_c_at("PP081", file, call->line, call->col,
                        "%%num digit count %lld exceeds 255", (long long)digits);
        return false;
    }
    if (digits == 0) {
        digits = -1;
    }
    static const char digitset[] =
        "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ@_";
    char raw[80];
    size_t rn = 0;
    uint64_t uv = (uint64_t)value;
    if (uv == 0) {
        raw[rn++] = '0';
    }
    while (uv > 0 && rn < sizeof raw) {
        raw[rn++] = digitset[uv % b];
        uv /= b;
    }
    /* 逆序 */
    for (size_t i = 0; i < rn / 2; i++) {
        char t = raw[i];
        raw[i] = raw[rn - 1 - i];
        raw[rn - 1 - i] = t;
    }
    SBuf o;
    sbuf_init(&o);
    sbuf_printf(&o, "%s", prefix);
    if (digits > 0) {
        if ((uint64_t)digits < rn) {
            sbuf_putn(&o, raw + (rn - (size_t)digits), (size_t)digits);
        } else {
            for (int64_t i = 0; i < digits - (int64_t)rn; i++) {
                sbuf_putc(&o, '0');
            }
            sbuf_putn(&o, raw, rn);
        }
    } else {
        sbuf_putn(&o, raw, rn);
    }
    pf_str(out, o.data ? o.data : "", o.len, call);
    sbuf_free(&o);
    return true;
}

static bool pf_tok_fn(PP *pp, const char *file, TokVec *tv, size_t pos,
                      size_t end, const Tok *call, ArgList *args, int depth,
                      TokVec *out) {
    (void)tv;
    (void)pos;
    (void)end;
    if (!pf_arity(pp, file, call, args->n, 1, 1)) {
        return false;
    }
    size_t len = 0;
    char *data = pf_arg_text(pp, file, &args->v[0], depth, &len, call->text,
                             call->line, true);
    if (!data) {
        return false;
    }
    TokVec lexed;
    tv_init(&lexed);
    bool ok = pp_lex(pp, file, call->line, data, false, &lexed);
    free(data);
    if (!ok) {
        tv_free(&lexed);
        return false;
    }
    for (size_t k = 0; k < lexed.n; k++) {
        tv_push(out, tok_clone(&lexed.v[k]));
    }
    pf_fix_lead(out, 0, call);
    tv_free(&lexed);
    return true;
}

/* ---------------- 选择族 ---------------- */

static bool pf_sel(PP *pp, const char *file, TokVec *tv, size_t pos, size_t end,
                   const Tok *call, ArgList *args, int depth, TokVec *out) {
    (void)tv;
    (void)pos;
    (void)end;
    if (args->n == 0) {
        return pf_arity(pp, file, call, 0, 1, (size_t)-1);
    }
    int64_t n = 0;
    if (!pf_arg_value(pp, file, &args->v[0], depth, &n)) {
        return false;
    }
    if (n < 1 || (size_t)n >= args->n) {
        diag_warn_c_at("PP084", file, call->line, call->col,
                       "%%%s selector %lld is out of range, expanding to "
                       "nothing",
                       call->text, (long long)n);
        return true; /* 空展开 */
    }
    return pf_pick(pp, file, &args->v[n], depth, call, out);
}

static bool pf_cond(PP *pp, const char *file, TokVec *tv, size_t pos,
                    size_t end, const Tok *call, ArgList *args, int depth,
                    TokVec *out) {
    (void)tv;
    (void)pos;
    (void)end;
    if (!pf_arity(pp, file, call, args->n, 2, 3)) {
        return false;
    }
    int64_t c = 0;
    if (!pf_arg_value(pp, file, &args->v[0], depth, &c)) {
        return false;
    }
    size_t pick = c != 0 ? 1 : 2;
    if (pick >= args->n) {
        return true; /* 假且无第三实参 → 空展开 */
    }
    return pf_pick(pp, file, &args->v[pick], depth, call, out);
}

static bool pf_selbits(PP *pp, const char *file, TokVec *tv, size_t pos,
                       size_t end, const Tok *call, ArgList *args, int depth,
                       TokVec *out) {
    (void)tv;
    (void)pos;
    (void)end;
    if (!pf_arity(pp, file, call, args->n, 1, 3)) {
        return false;
    }
    size_t idx = pp->bits >= 64 ? 2 : (pp->bits >= 32 ? 1 : 0);
    if (idx >= args->n) {
        idx = args->n - 1; /* 参数不足三个时最后一个重复 */
    }
    return pf_pick(pp, file, &args->v[idx], depth, call, out);
}

static bool pf_null(PP *pp, const char *file, TokVec *tv, size_t pos,
                    size_t end, const Tok *call, ArgList *args, int depth,
                    TokVec *out) {
    (void)pp;
    (void)file;
    (void)tv;
    (void)pos;
    (void)end;
    (void)call;
    (void)args;
    (void)depth;
    (void)out;
    return true; /* 实参既不展开也不输出 */
}

/* ---------------- 环境/文件族 ---------------- */

static bool pf_env(PP *pp, const char *file, TokVec *tv, size_t pos, size_t end,
                   const Tok *call, ArgList *args, int depth, TokVec *out) {
    (void)tv;
    (void)pos;
    (void)end;
    if (args->n == 0) {
        return pf_arity(pp, file, call, 0, 1, (size_t)-1);
    }
    /* 变量名可以是带引号的串，也可以是裸记号 */
    char *name = NULL;
    TokVec first;
    tv_clone(&first, &args->v[0]);
    tv_strip_comments(&first);
    if (first.n == 1 && first.v[0].kind == TK_STRING) {
        size_t n = 0;
        name = string_decode(file, &first.v[0], &n);
    } else if (first.n == 1) {
        name = str_dup(first.v[0].text);
    }
    tv_free(&first);
    if (!name) {
        return false;
    }
    const char *val = getenv(name);
    free(name);
    if (val) {
        pf_str(out, val, strlen(val), call);
        return true;
    }
    if (args->n > 1) {
        for (size_t k = 1; k < args->n; k++) {
            if (k > 1) {
                pf_comma(out, call);
            }
            if (!pf_pick(pp, file, &args->v[k], depth, call, out)) {
                return false;
            }
        }
        return true;
    }
    pf_str(out, "", 0, call);
    return true;
}

/* 存在则给出绝对路径，否则原样（不搜索 include 路径） */
static char *pf_abs_if_exists(const char *path) {
    if (!file_exists(path)) {
        return NULL;
    }
#ifdef _WIN32
    return _fullpath(NULL, path, 0);
#else
    return realpath(path, NULL);
#endif
}

static bool pf_realpath(PP *pp, const char *file, TokVec *tv, size_t pos,
                        size_t end, const Tok *call, ArgList *args, int depth,
                        TokVec *out) {
    (void)tv;
    (void)pos;
    (void)end;
    if (!pf_arity(pp, file, call, args->n, 1, 1)) {
        return false;
    }
    size_t len = 0;
    char *data = pf_arg_text(pp, file, &args->v[0], depth, &len, call->text,
                             call->line, true);
    if (!data) {
        return false;
    }
    char *abs = pf_abs_if_exists(data);
    if (abs) {
        pf_str(out, abs, strlen(abs), call);
        free(abs);
        free(data);
        return true;
    }
    pf_str(out, data, len, call);
    free(data);
    return true;
}

/* 只在 include 路径里找（实测不查源文件目录，也不查 CWD） */
static bool pf_pathsearch(PP *pp, const char *file, TokVec *tv, size_t pos,
                          size_t end, const Tok *call, ArgList *args,
                          int depth, TokVec *out) {
    (void)tv;
    (void)pos;
    (void)end;
    if (!pf_arity(pp, file, call, args->n, 1, 1)) {
        return false;
    }
    size_t len = 0;
    char *data = pf_arg_text(pp, file, &args->v[0], depth, &len, call->text,
                             call->line, true);
    if (!data) {
        return false;
    }
    for (int i = 0; i < pp->n_include_dirs; i++) {
        SBuf cand;
        sbuf_init(&cand);
        sbuf_printf(&cand, "%s/%s", pp->include_dirs[i], data);
        char *path = sbuf_steal(&cand);
        if (file_exists(path)) {
            pf_str(out, path, strlen(path), call);
            free(path);
            free(data);
            return true;
        }
        free(path);
    }
    pf_str(out, data, len, call);
    free(data);
    return true;
}

static bool pf_depend(PP *pp, const char *file, TokVec *tv, size_t pos,
                      size_t end, const Tok *call, ArgList *args, int depth,
                      TokVec *out) {
    (void)tv;
    (void)pos;
    (void)end;
    if (!pf_arity(pp, file, call, args->n, 1, 1)) {
        return false;
    }
    size_t len = 0;
    char *data = pf_arg_text(pp, file, &args->v[0], depth, &len, call->text,
                             call->line, true);
    if (!data) {
        return false;
    }
    dep_add(pp, data);
    pf_str(out, data, len, call);
    free(data);
    return true;
}

static bool pf_limit(PP *pp, const char *file, TokVec *tv, size_t pos,
                     size_t end, const Tok *call, ArgList *args, int depth,
                     TokVec *out) {
    (void)tv;
    (void)pos;
    (void)end;
    if (!pf_arity(pp, file, call, args->n, 1, 2)) {
        return false;
    }
    /* 两个实参都可能是带引号的串，也可能裸写 */
    const char *which = "current";
    char *whichbuf = NULL;
    if (args->n >= 2) {
        size_t n = 0;
        TokVec a;
        tv_clone(&a, &args->v[1]);
        tv_strip_comments(&a);
        if (a.n == 1 && a.v[0].kind == TK_STRING) {
            whichbuf = string_decode(file, &a.v[0], &n);
            if (!whichbuf) {
                tv_free(&a);
                return false;
            }
            which = whichbuf;
        } else if (a.n == 1) {
            whichbuf = str_dup(a.v[0].text);
            which = whichbuf;
        }
        tv_free(&a);
        if (!whichbuf) {
            diag_error_c_at("PP083", file, call->line, call->col,
                            "%%limit expects a limit name");
            return false;
        }
    }
    bool cur_ok = strcasecmp(which, "current") == 0;
    bool reset_ok = strcasecmp(which, "reset") == 0;
    bool def_ok = strcasecmp(which, "default") == 0;
    bool max_ok = strcasecmp(which, "maximum") == 0;
    if (!cur_ok && !reset_ok && !def_ok && !max_ok) {
        diag_error_c_at("PP083", file, call->line, call->col,
                        "%%limit selector '%s' is not "
                        "current/reset/default/maximum",
                        which);
        free(whichbuf);
        return false;
    }

    size_t len = 0;
    char *name = pf_arg_text(pp, file, &args->v[0], depth, &len, call->text,
                             call->line, false);
    if (!name) {
        free(whichbuf);
        return false;
    }
    int64_t result = 0;
    for (size_t i = 0; i < sizeof PP_LIMITS / sizeof PP_LIMITS[0]; i++) {
        if (strcasecmp(name, PP_LIMITS[i].name) != 0) {
            continue;
        }
        if (def_ok || reset_ok) {
            /* reset = 回到编译期默认（`%pragma limit` 只动 current） */
            result = PP_LIMITS[i].def;
        } else if (max_ok) {
            /* NASM 实测 4294967295，不是 INT64_MAX */
            result = 0xffffffffLL;
        } else {
            result = PP_LIMITS[i].cur(pp);
        }
        break;
    }
    free(name);
    free(whichbuf);
    pf_num(out, result, call);
    return true;
}

/* ---------------- %map ---------------- */

/* 按顶层 ':' 切规格 */
static void pf_split_colon(const TokVec *src, TokVec parts[3], int *nparts) {
    *nparts = 1;
    tv_init(&parts[0]);
    tv_init(&parts[1]);
    tv_init(&parts[2]);
    int paren = 0;
    int brace = 0;
    for (size_t i = 0; i < src->n; i++) {
        const Tok *t = &src->v[i];
        if (t->kind == TK_PUNCT) {
            if (strcmp(t->text, "(") == 0) {
                paren++;
            } else if (strcmp(t->text, ")") == 0) {
                if (paren > 0) {
                    paren--;
                }
            } else if (strcmp(t->text, "{") == 0) {
                brace++;
            } else if (strcmp(t->text, "}") == 0) {
                if (brace > 0) {
                    brace--;
                }
            } else if (strcmp(t->text, ":") == 0 && paren == 0 && brace == 0) {
                if (*nparts < 3) {
                    (*nparts)++;
                }
                continue;
            }
        }
        tv_push(&parts[*nparts - 1], tok_clone(t));
    }
}

static bool pf_map(PP *pp, const char *file, TokVec *tv, size_t pos, size_t end,
                   const Tok *call, ArgList *args, int depth, TokVec *out) {
    (void)tv;
    (void)pos;
    (void)end;
    if (args->n == 0) {
        return pf_arity(pp, file, call, 0, 1, (size_t)-1);
    }
    TokVec parts[3];
    int nparts = 0;
    pf_split_colon(&args->v[0], parts, &nparts);

    bool ok = false;
    do {
        if (parts[0].n != 1 ||
            (parts[0].v[0].kind != TK_IDENT &&
             parts[0].v[0].kind != TK_MREF)) {
            diag_error_c_at("PP082", file, call->line, call->col,
                            "%%map expects a macro name as its first argument");
            break;
        }
        int64_t groupsize = 1;
        if (nparts >= 3 && parts[2].n > 0) {
            if (!pf_arg_value(pp, file, &parts[2], depth, &groupsize)) {
                break;
            }
            if (groupsize < 1) {
                diag_error_c_at("PP082", file, call->line, call->col,
                                "%%map group size must be positive");
                break;
            }
        }
        size_t rest = args->n - 1;
        if (rest == 0) {
            ok = true; /* 没有额外实参 → 空展开 */
            break;
        }
        if ((size_t)groupsize > rest || rest % (size_t)groupsize != 0) {
            diag_error_c_at("PP082", file, call->line, call->col,
                            "%%map cannot split %lu argument(s) into groups of "
                            "%lld",
                            (unsigned long)rest, (long long)groupsize);
            break;
        }
        bool bad = false;
        size_t from = out->n;
        for (size_t base = 1; base < args->n && !bad; base += (size_t)groupsize) {
            /* 拼出 `name(固定参数…, 组内实参…)` 再递归展开一代 */
            TokVec sub;
            tv_init(&sub);
            Tok head = tok_clone(&parts[0].v[0]);
            head.sp_before = 0;
            head.sp_count = 0;
            free(head.ws);
            head.ws = NULL;
            tv_push(&sub, head);
            Tok lp = {0};
            lp.kind = TK_PUNCT;
            lp.text = str_dup("(");
            lp.line = call->line;
            lp.col = call->col;
            tv_push(&sub, lp);
            /* 第二段是「固定参数列表」：省略 = 无参数；`()` = **一个空参数**
             * （手册 5.5.14，实测 `%map(w:(),1,2)` 调 `w(,1)`）；
             * 其余按原样铺开。 */
            bool have_params = false;
            if (nparts >= 2 && parts[1].n > 0) {
                if (parts[1].n == 2 && parts[1].v[0].kind == TK_PUNCT &&
                    strcmp(parts[1].v[0].text, "(") == 0 &&
                    parts[1].v[1].kind == TK_PUNCT &&
                    strcmp(parts[1].v[1].text, ")") == 0) {
                    have_params = true; /* 只留逗号 → 一个空参数 */
                } else {
                    for (size_t k = 0; k < parts[1].n; k++) {
                        tv_push(&sub, tok_clone(&parts[1].v[k]));
                    }
                    have_params = true;
                }
            }
            if (have_params) {
                Tok cm = {0};
                cm.kind = TK_PUNCT;
                cm.text = str_dup(",");
                cm.line = call->line;
                cm.col = call->col;
                tv_push(&sub, cm);
            }
            for (size_t k = 0; k < (size_t)groupsize; k++) {
                if (k > 0) {
                    Tok cm = {0};
                    cm.kind = TK_PUNCT;
                    cm.text = str_dup(",");
                    cm.line = call->line;
                    cm.col = call->col;
                    tv_push(&sub, cm);
                }
                for (size_t j = 0; j < args->v[base + k].n; j++) {
                    tv_push(&sub, tok_clone(&args->v[base + k].v[j]));
                }
            }
            Tok rp = {0};
            rp.kind = TK_PUNCT;
            rp.text = str_dup(")");
            rp.line = call->line;
            rp.col = call->col;
            tv_push(&sub, rp);
            if (!pp_expand(pp, file, &sub, depth + 1)) {
                tv_free(&sub);
                bad = true;
                break;
            }
            if (base > 1) {
                pf_comma(out, call);
            }
            for (size_t k = 0; k < sub.n; k++) {
                tv_push(out, tok_clone(&sub.v[k]));
            }
            tv_free(&sub);
        }
        pf_fix_lead(out, from, call);
        ok = !bad;
    } while (0);

    for (int i = 0; i < 3; i++) {
        tv_free(&parts[i]);
    }
    return ok;
}

/* ---------------- %is*() 族 ---------------- */

static bool pf_is(PP *pp, const char *file, TokVec *tv, size_t pos, size_t end,
                  const Tok *call, ArgList *args, int depth, TokVec *out) {
    (void)tv;
    (void)pos;
    (void)end;
    (void)depth;
    const struct PpFuncEntry *f = ppfunc_lookup(call->text);
    if (!f) {
        return false;
    }
    /* 重建「指令 + 实参」形状的记号流，喂给 %if 同一份求值器 */
    TokVec sub;
    tv_init(&sub);
    Tok dummy = {0};
    dummy.kind = TK_MREF;
    dummy.text = str_dup(f->name);
    dummy.line = call->line;
    dummy.col = call->col;
    tv_push(&sub, dummy);
    for (size_t k = 0; k < args->n; k++) {
        if (k > 0) {
            Tok cm = {0};
            cm.kind = TK_PUNCT;
            cm.text = str_dup(",");
            cm.line = call->line;
            cm.col = call->col;
            tv_push(&sub, cm);
        }
        for (size_t j = 0; j < args->v[k].n; j++) {
            tv_push(&sub, tok_clone(&args->v[k].v[j]));
        }
    }
    bool r;
    if (f->is_cond && f->cond == CA_EXPR) {
        r = cond_expr(pp, file, &sub, f->negate);
    } else {
        r = cond_eval(pp, file, &sub, f->cond, f->name);
    }
    tv_free(&sub);
    pf_num(out, r ? 1 : 0, call);
    return true;
}

/* ---------------- 分派表 ---------------- */

static const struct PpFuncEntry PP_FUNCS[] = {
    /* 数值 */
    {"abs", false, CA_EXPR, false, pf_abs},
    {"eval", false, CA_EXPR, false, pf_eval},
    {"hex", false, CA_EXPR, false, pf_hex},
    {"count", false, CA_EXPR, false, pf_count},
    {"find", false, CA_EXPR, false, pf_find_cs},
    {"findi", false, CA_EXPR, false, pf_findi},
    {"strlen", false, CA_EXPR, false, pf_strlen},
    {"ord", false, CA_EXPR, false, pf_ord},
    {"limit", false, CA_EXPR, false, pf_limit},
    /* 字符串（%str 的展开走既有 expand_str_op，表内只为 %isdef(%str) 认名） */
    {"str", false, CA_EXPR, false, NULL},
    {"substr", false, CA_EXPR, false, pf_substr},
    {"strcat", false, CA_EXPR, false, pf_strcat},
    {"hs2b", false, CA_EXPR, false, pf_hs2b},
    {"b2hs", false, CA_EXPR, false, pf_b2hs},
    {"chr", false, CA_EXPR, false, pf_chr},
    {"num", false, CA_EXPR, false, pf_num_fn},
    {"tok", false, CA_EXPR, false, pf_tok_fn},
    /* 选择 */
    {"sel", false, CA_EXPR, false, pf_sel},
    {"cond", false, CA_EXPR, false, pf_cond},
    {"selbits", false, CA_EXPR, false, pf_selbits},
    {"null", false, CA_EXPR, false, pf_null},
    {"map", false, CA_EXPR, false, pf_map},
    /* 环境/文件 */
    {"env", false, CA_EXPR, false, pf_env},
    {"realpath", false, CA_EXPR, false, pf_realpath},
    {"pathsearch", false, CA_EXPR, false, pf_pathsearch},
    {"depend", false, CA_EXPR, false, pf_depend},
    /* 谓词族（%str 另有既有实现，见 ppfunc_expand） */
    {"is", true, CA_EXPR, false, NULL},
    {"isn", true, CA_EXPR, true, NULL},
    {"isdef", true, CA_DEF, false, NULL},
    {"isndef", true, CA_NDEF, false, NULL},
    {"isdefalias", true, CA_DEFALIAS, false, NULL},
    {"isndefalias", true, CA_NDEFALIAS, false, NULL},
    {"isdirective", true, CA_DIR, false, NULL},
    {"isndirective", true, CA_NDIR, false, NULL},
    {"isfile", true, CA_FILE, false, NULL},
    {"isnfile", true, CA_NFILE, false, NULL},
    {"isusable", true, CA_USABLE, false, NULL},
    {"isnusable", true, CA_NUSABLE, false, NULL},
    {"isusing", true, CA_USING, false, NULL},
    {"isnusing", true, CA_NUSING, false, NULL},
    {"isidn", true, CA_IDN, false, NULL},
    {"isnidn", true, CA_NIDN, false, NULL},
    {"isidni", true, CA_IDNI, false, NULL},
    {"isnidni", true, CA_NIDNI, false, NULL},
    {"isnum", true, CA_NUM, false, NULL},
    {"isnnum", true, CA_NNUM, false, NULL},
    {"isstr", true, CA_STR, false, NULL},
    {"isnstr", true, CA_NSTR, false, NULL},
    {"istoken", true, CA_TOKEN, false, NULL},
    {"isntoken", true, CA_NTOKEN, false, NULL},
    {"isempty", true, CA_EMPTY, false, NULL},
    {"isnempty", true, CA_NEMPTY, false, NULL},
    {"isctx", true, CA_CTX, false, NULL},
    {"isnctx", true, CA_NCTX, false, NULL},
    {"isenv", true, CA_ENV, false, NULL},
    {"isnenv", true, CA_NENV, false, NULL},
    {"ismacro", true, CA_MDEF, false, NULL},
    {"isnmacro", true, CA_NMDEF, false, NULL},
};

static const struct PpFuncEntry *ppfunc_lookup(const char *name) {
    for (size_t i = 0; i < sizeof PP_FUNCS / sizeof PP_FUNCS[0]; i++) {
        if (strcasecmp(name, PP_FUNCS[i].name) == 0) {
            return &PP_FUNCS[i];
        }
    }
    return NULL;
}

static bool ppfunc_expand(PP *pp, const char *file, TokVec *tv, size_t *pi,
                          int depth) {
    size_t pos = *pi;
    const Tok *call = &tv->v[pos];
    const struct PpFuncEntry *f = ppfunc_lookup(call->text);
    if (!f) {
        (*pi)++;
        return true;
    }
    /* 只认紧邻无空格的 '('，否则按字面量透传（%str 既有口径） */
    if (pos + 1 >= tv->n || tv->v[pos + 1].kind != TK_PUNCT ||
        strcmp(tv->v[pos + 1].text, "(") != 0 || tv->v[pos + 1].sp_before) {
        (*pi)++;
        return true;
    }
    if (strcasecmp(call->text, "str") == 0) {
        return expand_str_op(pp, file, tv, pi, depth);
    }

    size_t end = 0;
    ArgList args;
    if (!parse_args(pp, file, tv, pos + 1, true, &end, &args)) {
        return false;
    }
    TokVec out;
    tv_init(&out);
    bool ok;
    if (f->is_cond) {
        ok = pf_is(pp, file, tv, pos, end, call, &args, depth, &out);
    } else if (f->fn) {
        ok = f->fn(pp, file, tv, pos, end, call, &args, depth, &out);
    } else {
        ok = false; /* %str 已在上面分流，其余无处理函数的表项不存在 */
    }
    args_free(&args);
    if (!ok) {
        tv_free(&out);
        return false;
    }
    size_t nout = out.n;
    int lead = call->sp_before;
    tv_remove(tv, pos, end - pos);
    tv_insert(tv, pos, &out);
    if (nout == 0) {
        pf_fix_lead_empty(tv, pos, lead);
    }
    pp->line_changed = true;
    *pi = pos + nout;
    return true;
}

/* 条件码的反向对（ADR-0076 D5）。15 对逐条量自 `nasm -E`：`pe↔po`、
 * `nae→ae`、`na→a` 三处用「加/去 n 前缀」推都会错，必须查表。 */
static const char *const cc_pairs[][2] = {
    {"o", "no"},   {"b", "nb"},   {"c", "nc"},   {"nae", "ae"},
    {"e", "ne"},   {"z", "nz"},   {"be", "nbe"}, {"na", "a"},
    {"s", "ns"},   {"p", "np"},   {"pe", "po"},  {"l", "nl"},
    {"nge", "ge"}, {"le", "nle"}, {"ng", "g"},
};

/* 查条件码，返回表里的小写规范化拼写；不是条件码返回 NULL。
 * invert 为真时返回反向对（`%-N`），否则返回自身（`%+N` 的规范化）。 */
static const char *cc_lookup(const char *s, bool invert) {
    for (size_t i = 0; i < sizeof cc_pairs / sizeof cc_pairs[0]; i++) {
        for (int j = 0; j < 2; j++) {
            if (strcasecmp(s, cc_pairs[i][j]) == 0) {
                return cc_pairs[i][invert ? 1 - j : j];
            }
        }
    }
    return NULL;
}

/* 取 `in->v[*pi]` 起的带符号十进制（可前置 `-`），推进 *pi。 */
static bool scan_signed_number(const TokVec *in, size_t *pi, size_t end,
                               long *out) {
    size_t i = *pi;
    bool neg = false;
    if (i < end && in->v[i].kind == TK_PUNCT &&
        strcmp(in->v[i].text, "-") == 0) {
        neg = true;
        i++;
    }
    if (i >= end || in->v[i].kind != TK_NUMBER ||
        !all_digits_str(in->v[i].text)) {
        return false;
    }
    long v = strtol(in->v[i].text, NULL, 10);
    *out = neg ? -v : v;
    *pi = i + 1;
    return true;
}

/* `%{A}` / `%{A:B}`：把第 A..B 个实参用逗号连接，A>B 时反向。
 * 端点可用负索引（-1 = 最后一个），越界报 PP077（ADR-0076 D4）。 */
static bool push_param_range(const MacroFrame *mf, const TokVec *in, size_t *pi,
                             const char *file, int line, TokVec *out) {
    size_t i = *pi; /* 指向 `%` */
    size_t end = in->n;
    const Tok *pct = &in->v[i];
    i += 2; /* 跳过 `%` 与 `{` */

    long a = 0, b = 0;
    if (!scan_signed_number(in, &i, end, &a)) {
        diag_error_c("PP077", file, line,
                     "invalid parameter range in macro '%s'", mf->name);
        return false;
    }
    bool pair = false;
    if (i < end && in->v[i].kind == TK_PUNCT &&
        strcmp(in->v[i].text, ":") == 0) {
        i++;
        if (!scan_signed_number(in, &i, end, &b)) {
            diag_error_c("PP077", file, line,
                         "invalid parameter range in macro '%s'", mf->name);
            return false;
        }
        pair = true;
    }
    if (i >= end || in->v[i].kind != TK_PUNCT ||
        strcmp(in->v[i].text, "}") != 0) {
        diag_error_c("PP077", file, line,
                     "unterminated parameter range in macro '%s'", mf->name);
        return false;
    }
    i++;
    if (!pair) {
        b = a;
    }

    int argc = mf->actual_nargs;
    long ra = a > 0 ? a : (a < 0 ? (long)argc + a + 1 : 0);
    long rb = b > 0 ? b : (b < 0 ? (long)argc + b + 1 : 0);
    if (ra < 1 || ra > argc || rb < 1 || rb > argc) {
        diag_error_c("PP077", file, line,
                     "macro parameters out of range in %s of macro '%s' "
                     "(%d parameter(s))", pair ? "%{A:B}" : "%{A}", mf->name,
                     argc);
        return false;
    }

    long step = ra <= rb ? 1 : -1;
    bool first = true;
    for (long k = ra;; k += step) {
        bool head = first;
        if (!first) {
            Tok comma = {0};
            comma.kind = TK_PUNCT;
            comma.text = str_dup(",");
            comma.line = line;
            comma.col = pct->col;
            tv_push(out, comma);
        }
        first = false;
        const TokVec *av = &mf->args.v[k - 1];
        for (size_t q = 0; q < av->n; q++) {
            Tok c = tok_clone(&av->v[q]);
            c.line = line;
            if (q == 0 && head) {
                c.sp_before = pct->sp_before;
                c.sp_count = pct->sp_count;
            }
            tv_push(out, c);
        }
        if (k == rb) {
            break;
        }
    }
    *pi = i - 1; /* 由调用方的 for 自增跳过 `}` */
    return true;
}

/* 宏体行代入：%0/%1..%N → 实参，%%name → 唯一的局部标签，
 * %local 声明的名字 → ..@<序号>.<名字>。
 * 生成记号的 line 统一指向调用行，便于诊断。 */
static bool body_substitute(const MacroFrame *mf, const TokVec *in,
                            const char *file, int line, TokVec *out) {
    tv_init(out);
    bool ok = true;

    /* %local 的参数是声明名而非代码，不做代入 */
    if (in->n > 0 && in->v[0].kind == TK_MREF &&
        strcasecmp(in->v[0].text, "local") == 0) {
        for (size_t i = 0; i < in->n; i++) {
            Tok c = tok_clone(&in->v[i]);
            c.line = line;
            tv_push(out, c);
        }
        return true;
    }

    for (size_t i = 0; i < in->n; i++) {
        const Tok *t = &in->v[i];

        /* %%name：局部标签，展开为 ..@<序号>.<name> */
        if (t->kind == TK_LITPCT && strcmp(t->text, "%%") == 0 &&
            i + 1 < in->n && in->v[i + 1].kind == TK_IDENT &&
            in->v[i + 1].sp_before == 0) {
            const Tok *nm = &in->v[i + 1];
            SBuf sb;
            sbuf_init(&sb);
            sbuf_printf(&sb, "..@%lu.%s", mf->id, nm->text);
            Tok c = {0};
            c.kind = TK_IDENT;
            c.text = sbuf_steal(&sb);
            c.line = line;
            c.col = t->col;
            c.sp_before = t->sp_before;
            c.sp_count = t->sp_count;
            c.ws = t->ws ? str_dup(t->ws) : NULL;
            tv_push(out, c);
            i++;
            continue;
        }

        /* %local 声明的名字：整次调用内替换为 ..@<序号>.<名字> */
        if (t->kind == TK_IDENT && is_local_name(mf, t->text)) {
            SBuf sb;
            sbuf_init(&sb);
            sbuf_printf(&sb, "..@%lu.%s", mf->id, t->text);
            Tok c = {0};
            c.kind = TK_IDENT;
            c.text = sbuf_steal(&sb);
            c.line = line;
            c.col = t->col;
            c.sp_before = t->sp_before;
            c.sp_count = t->sp_count;
            c.ws = t->ws ? str_dup(t->ws) : NULL;
            tv_push(out, c);
            continue;
        }

        if (t->kind == TK_MREF && strcmp(t->text, "00") == 0) {
            /* %00：%% 局部标签的前缀 ..@<序号>. */
            SBuf sb;
            sbuf_init(&sb);
            sbuf_printf(&sb, "..@%lu.", mf->id);
            Tok c = {0};
            c.kind = TK_IDENT;
            c.text = sbuf_steal(&sb);
            c.line = line;
            c.col = t->col;
            c.sp_before = t->sp_before;
            c.sp_count = t->sp_count;
            c.ws = t->ws ? str_dup(t->ws) : NULL;
            tv_push(out, c);
            continue;
        }

        if (t->kind == TK_MREF &&
            (strcmp(t->text, "?") == 0 || strcmp(t->text, "??") == 0)) {
            /* %?：调用拼写；%??：声明拼写 */
            const char *nm = t->text[1] ? mf->declared : mf->invoked;
            Tok c = {0};
            c.kind = TK_IDENT;
            c.text = str_dup(nm);
            c.line = line;
            c.col = t->col;
            c.sp_before = t->sp_before;
            c.sp_count = t->sp_count;
            c.ws = t->ws ? str_dup(t->ws) : NULL;
            c.no_expand = true; /* `%?` 自名不能再调用同名宏（vtern） */
            tv_push(out, c);
            continue;
        }

        /* `%{A}` / `%{A:B}`：参数范围（ADR-0076 D4） */
        if (t->kind == TK_LITPCT && strcmp(t->text, "%") == 0 &&
            i + 1 < in->n && in->v[i + 1].kind == TK_PUNCT &&
            strcmp(in->v[i + 1].text, "{") == 0 &&
            in->v[i + 1].sp_before == 0) {
            size_t pi = i;
            if (!push_param_range(mf, in, &pi, file, line, out)) {
                ok = false;
            }
            i = pi;
            continue;
        }

        /* `%+N`（校验）/ `%-N`（反转）条件码（ADR-0076 D5）。
         * 只有**裸十进制**（TK_NUMBER）才算条件码形式；`%+%2` 那种右侧是
         * 参数引用的写法仍是记号粘贴，与 nasm 一致。 */
        {
            bool plus = t->kind == TK_CONCAT && strcmp(t->text, "%+") == 0;
            bool minus = t->kind == TK_LITPCT && strcmp(t->text, "%") == 0 &&
                         i + 1 < in->n && in->v[i + 1].kind == TK_PUNCT &&
                         strcmp(in->v[i + 1].text, "-") == 0 &&
                         in->v[i + 1].sp_before == 0;
            size_t numat = minus ? i + 2 : i + 1;
            const Tok *num = (numat < in->n) ? &in->v[numat] : NULL;
            if ((plus || minus) && num && num->kind == TK_NUMBER &&
                num->sp_before == 0 && all_digits_str(num->text)) {
                long idx = strtol(num->text, NULL, 10);
                if (idx == 0 || idx > mf->nargs) {
                    diag_error_c("PP020", file, line,
                                 "parameter %%%ld out of range in macro '%s' "
                                 "(%d parameter(s))", idx, mf->name,
                                 mf->nargs);
                    ok = false;
                } else {
                    const TokVec *av = ((size_t)idx <= mf->args.n)
                                           ? &mf->args.v[idx - 1]
                                           : NULL;
                    const char *cc =
                        (av && av->n == 1 && av->v[0].kind == TK_IDENT)
                            ? cc_lookup(av->v[0].text, minus)
                            : NULL;
                    if (!cc) {
                        diag_error_c("PP078", file, line,
                                     "macro parameter %%%c%ld is not a "
                                     "condition code in macro '%s'",
                                     minus ? '-' : '+', idx, mf->name);
                        ok = false;
                    } else {
                        Tok c = {0};
                        c.kind = TK_IDENT;
                        c.text = str_dup(cc);
                        c.line = line;
                        c.col = t->col;
                        c.sp_before = t->sp_before;
                        c.sp_count = t->sp_count;
                        c.ws = t->ws ? str_dup(t->ws) : NULL;
                        tv_push(out, c);
                    }
                }
                i = numat;
                continue;
            }
        }

        if (t->kind == TK_MREF && all_digits_str(t->text)) {
            long idx = strtol(t->text, NULL, 10);
            if (idx > mf->nargs) {
                diag_error_c("PP020", file, line,
                             "parameter %%%ld out of range in macro '%s' "
                             "(%d parameter(s))",
                             idx, mf->name, mf->nargs);
                ok = false;
                continue;
            }
            if (idx == 0) {
                Tok c = {0};
                char buf[24];
                snprintf(buf, sizeof buf, "%d", mf->actual_nargs);
                c.kind = TK_NUMBER;
                c.text = str_dup(buf);
                c.line = line;
                c.col = t->col;
                c.sp_before = t->sp_before;
                c.sp_count = t->sp_count;
                c.ws = t->ws ? str_dup(t->ws) : NULL;
                tv_push(out, c);
            } else if ((size_t)idx > mf->args.n) {
                /* 在声明的形参范围内、但这次调用没有这个实参：空展开。
                 * 补齐只补到 `min + 默认值个数`（ADR-0076 D3），所以
                 * `args.v[idx-1]` 可能不存在，这里必须挡掉。 */
                continue;
            } else {
                const TokVec *a = &mf->args.v[idx - 1];
                for (size_t k = 0; k < a->n; k++) {
                    Tok c = tok_clone(&a->v[k]);
                    c.line = line;
                    if (k == 0) {
                        c.sp_before = t->sp_before;
                        c.sp_count = t->sp_count;
                        c.col = t->col;
                        tok_set_ws(&c, t->ws);
                    }
                    tv_push(out, c);
                }
            }
            continue;
        }

        Tok c = tok_clone(t);
        c.line = line;
        tv_push(out, c);
    }
    return ok;
}

static bool exec_source(PP *pp, Src *src, bool in_macro_body, int depth);
static bool exec_line(PP *pp, Src *src, const char *file, int line_no,
                      int def_line, const char *text, bool in_macro_body,
                      int depth);

/* 释放 %local 声明的局部标识符 */
static void mframe_locals_free(MacroFrame *mf) {
    for (size_t i = 0; i < mf->n_locals; i++) {
        free(mf->locals[i]);
    }
    free(mf->locals);
    mf->locals = NULL;
    mf->n_locals = 0;
    mf->cap_locals = 0;
}

/* `MIN+` 贪婪形参：把第 keep 个起的实参合并成一个（逗号连接、无空格）。
 * 保留前 keep-1 个，其余并进第 keep 个（ADR-0076 D2，判据是 `nasm -E`
 * 的展开文本 ` db 1,2,3`）。 */
static void args_merge_tail(ArgList *args, int keep) {
    if (keep < 1 || (int)args->n <= keep) {
        return;
    }
    TokVec merged;
    tv_init(&merged);
    for (size_t i = (size_t)(keep - 1); i < args->n; i++) {
        if (i > (size_t)(keep - 1)) {
            Tok comma = {0};
            comma.kind = TK_PUNCT;
            comma.text = str_dup(",");
            if (args->v[i].n > 0) {
                comma.line = args->v[i].v[0].line;
                comma.col = args->v[i].v[0].col;
            }
            tv_push(&merged, comma);
        }
        for (size_t k = 0; k < args->v[i].n; k++) {
            tv_push(&merged, tok_clone(&args->v[i].v[k]));
        }
        tv_free(&args->v[i]);
    }
    args->n = (size_t)(keep - 1);
    arglist_append(args, &merged);
    tv_free(&merged);
}

/* 调用多行宏：按实参个数选择重载，建立宏上下文并逐行执行宏体 */
static void invoke_multiline(PP *pp, const char *file, int line, TokVec *tv,
                             const char *name, int depth) {
    if (depth >= pp->max_depth) {
        diag_error_c_at("PP033", file, line, tv_col(tv, 0),
                        "macro expansion depth exceeds %d (recursive macro?)",
                        pp->max_depth);
        return;
    }

    size_t end = tv->n;
    while (end > 1 && tok_is_comment(&tv->v[end - 1])) {
        end--;
    }
    ArgList args;
    split_args(tv, 1, end, &args);
    int n_defs = 0;
    const Macro *m =
        ms_find_multi_args(pp->mmacros, name, (int)args.n, &n_defs);
    if (!m) {
        int col = tv_col(tv, 0);
        if (n_defs == 0) {
            diag_error_c_at("PP028", file, line, col, "macro '%s' is not defined",
                            name);
        } else if (n_defs == 1) {
            /* 单一定义沿用既有的精确诊断文字 */
            const Macro *only = ms_find(pp->mmacros, name);
            if (!only) {
                only = ms_find_icase(pp->mmacros, name);
            }
            if (only && only->min_params == only->max_params) {
                diag_error_c_at("PP029", file, line, col,
                                "macro '%s' expects %d argument(s), got %lu",
                                only->name, only->nparams,
                                (unsigned long)args.n);
            } else {
                diag_error_c_at("PP030", file, line, col,
                                "macro '%s' expects between %d and %d "
                                "argument(s), got %lu",
                                only ? only->name : name,
                                only ? only->min_params : 0,
                                only ? only->max_params : 0,
                                (unsigned long)args.n);
            }
        } else {
            diag_error_c_at("PP031", file, line, col,
                            "no overload of macro '%s' accepts %lu argument(s)",
                            name, (unsigned long)args.n);
        }
        args_free(&args);
        return;
    }

    /* 普通 %macro 不得直接或间接递归自身；不同参数范围的重载视为
     * 不同定义，允许相互调用（%rmacro 允许任意递归，仍受深度上限约束）。 */
    if (!m->recursive) {
        for (const MacroFrame *f = pp->mframe; f; f = f->prev) {
            if (strcmp(f->name, m->name) == 0 &&
                f->min_params == m->min_params &&
                f->max_params == m->max_params) {
                diag_error_c_at("PP032", file, line, tv_col(tv, 0),
                                "recursive invocation of macro '%s' "
                                "(declare with %%rmacro)",
                                m->name);
                args_free(&args);
                return;
            }
        }
    }
    int actual = (int)args.n;

    /* 贪婪形态先合并，合并后 argc 恒等于 min_params */
    if (m->greedy) {
        args_merge_tail(&args, m->min_params);
        actual = (int)args.n;
    }

    MacroFrame mf;
    memset(&mf, 0, sizeof mf);
    mf.prev = pp->mframe;
    mf.args = args;
    mf.name = str_dup(m->name);
    mf.def_file_copy = m->def_file ? str_dup(m->def_file) : NULL;
    mf.declared = str_dup(m->decl_name);
    mf.invoked = str_dup(tv->v[0].text);
    mf.nargs = actual; /* 默认值解析期间只能引用已就位实参 */
    mf.actual_nargs = actual;
    mf.min_params = m->min_params;
    mf.max_params = m->max_params;
    mf.id = ++pp->macro_serial;
    mf.file = file;
    mf.line = line;
    strvec_init(&mf.body);

    /* 补齐可选参数：默认值按 MIN+1 起的参数位置顺序对应，未提供则为空。
     * 默认值中的 %N/%?/%??/%00/%% 在代入时按已就位实参解析。
     *
     * 补齐上界是 `min + 默认值个数`（再截断到 max），**不是** max_params：
     * `%macro r 1-3 7` 调 `r 5` 时 NASM 的 `%0` 是 2 而不是 3（ADR-0076 D3）。
     * 贪婪形态不补齐（`%macro g 1+ 9` 调 `g 1,2` 的 `%0` 仍是 1）。 */
    int fill = m->min_params + (int)m->n_defaults;
    if (fill > m->max_params) {
        fill = m->max_params;
    }
    if (m->greedy) {
        fill = (int)mf.args.n;
    }
    bool ok = true;
    while (ok && (int)mf.args.n < fill) {
        int di = (int)mf.args.n - m->min_params;
        mf.nargs = (int)mf.args.n; /* 已就位实参数量随补齐递增 */
        if (di >= 0 && (size_t)di < m->n_defaults) {
            TokVec resolved;
            ok = body_substitute(&mf, &m->defaults[di], file, line,
                                 &resolved);
            if (ok) {
                arglist_append(&mf.args, &resolved);
            }
            tv_free(&resolved);
        } else {
            arglist_append(&mf.args, NULL);
        }
    }
    if (!ok) {
        args_free(&mf.args);
        free(mf.name);
        free(mf.declared);
        free(mf.invoked);
        mframe_locals_free(&mf);
        return;
    }
    mf.nargs = m->max_params;             /* `%N` 可引用的上界 */
    mf.actual_nargs = (int)mf.args.n;     /* `%0` / `%{A:B}` 的端点口径 */

    for (size_t i = 0; i < m->n_lines; i++) {
        strvec_push(&mf.body, str_dup(m->lines[i]), line);
    }

    pp->mframe = &mf;
    TraceFrame tf;
    tf.prev = pp->trace;
    tf.name = mf.invoked;
    tf.file = file;
    tf.line = line;
    tf.col = tv_col(tv, 0);
    tf.def_file = mf.def_file_copy;
    tf.def_off = m->def_off;
    tf.def_line = 0; /* exec_source() 每取一行宏体就刷新 */
    tf.iteration = 0;
    tf.iter_total = 0;
    tf.single = false;
    pp->trace = &tf;
    size_t base = pp->n_cond;
    Src body;
    src_init_lines(&body, mf.body.v, NULL, mf.body.n, line, file);
    /* 定义处行号只给 __?LINE?__；诊断/行标记仍沿用调用点行号。 */
    body.def_line_nums = m->line_nos;
    exec_source(pp, &body, true, depth + 1);
    src_destroy(&body);
    pp->trace = tf.prev;
    if (mf.exit || pp->fatal) {
        /* %exitmacro/%fatal 可能停在未闭合的 %if 中：静默丢弃宏的条件栈 */
        pp->n_cond = base;
    } else {
        cond_check_base(pp, base);
    }
    pp->mframe = mf.prev;

    strvec_free(&mf.body);
    args_free(&mf.args);
    free(mf.name);
    free(mf.def_file_copy);
    free(mf.declared);
    free(mf.invoked);
    mframe_locals_free(&mf);
}

/* `.nolist` 是 NASM 3.x 的清单修饰：紧跟参数个数（或 MIN-MAX 区间）之后，
 * 表示「不要把本宏的展开写进清单」。tatum 不出清单，故接受后摘除即可。
 * 只摘除位置正确的那一个，其余位置的 `.nolist` 交给后续的严格校验
 * （ADR-0040 D1）。 */
static void strip_nolist_qualifier(TokVec *tv, size_t end) {
    for (size_t i = 3; i < end; i++) {
        if (tv->v[i].kind != TK_IDENT ||
            strcasecmp(tv->v[i].text, ".nolist") != 0) {
            continue;
        }
        /* 只认紧跟在参数规格之后的 `.nolist`：`4`、`1-2`、`1+`、
         * `1-2+`、`1-*` 及其组合；默认值表达式里的同名记号不碰。 */
        bool spec_tail = true;
        for (size_t k = 3; k < i; k++) {
            const Tok *t = &tv->v[k];
            if (t->kind == TK_NUMBER) {
                continue;
            }
            if (t->kind == TK_PUNCT &&
                (strcmp(t->text, "-") == 0 || strcmp(t->text, "+") == 0 ||
                 strcmp(t->text, "*") == 0)) {
                continue;
            }
            spec_tail = false;
            break;
        }
        if (spec_tail) {
            tv_remove(tv, i, 1);
        }
        return;
    }
}

/* %macro/%imacro/%rmacro/%irmacro name <count> | <min>-<max> [default,...]：
 * 定义多行宏，捕获到匹配的 %endmacro。 */
static void handle_macro_def(PP *pp, Src *src, const char *file, int line,
                             TokVec *tv, bool icase, bool recursive) {
    const char *dname = recursive ? (icase ? "irmacro" : "rmacro")
                                  : (icase ? "imacro" : "macro");
    bool sig_ok = true;
    const char *name = NULL;
    int min_params = 0;
    int max_params = 0;
    bool macro_greedy = false; /* 仅 `MIN+` 形态置位（ADR-0076 D2） */
    strip_nolist_qualifier(tv, arg_end(tv));
    size_t end = arg_end(tv);
    ArgList defaults;
    defaults.v = NULL;
    defaults.n = 0;

    if (end < 3 || tv->v[1].kind != TK_IDENT) {
        diag_error_c("PP009", file, line,
                     "%%%s requires a name and a parameter count", dname);
        sig_ok = false;
    } else {
        name = tv->v[1].text;
        if (tv->v[2].kind != TK_NUMBER ||
            !all_digits_str(tv->v[2].text)) {
            diag_error_c("PP010", file, line,
                         "%%%s parameter count must be a decimal number",
                         dname);
            sig_ok = false;
        } else {
            unsigned long first = strtoul(tv->v[2].text, NULL, 10);
            /* 规格后缀（ADR-0076 D1）：
             *   3        精确；  1-3   区间；  1-*  无上界；  1+  贪婪无上界
             * 贪婪与无上界都把 max 记成 INT_MAX，重载匹配与 overlap 检查复用。 */
            size_t di = 3; /* 默认值列表起点 */
            bool greedy = false;
            if (first > (unsigned long)INT_MAX) {
                diag_error_c("PP011", file, line,
                             "%%%s parameter count is too large", dname);
                sig_ok = false;
            } else if (end > 3 && tv->v[3].kind == TK_PUNCT &&
                       strcmp(tv->v[3].text, "-") == 0) {
                /* MIN-MAX 范围形式，MAX 也可以是 `*`（无上界） */
                if (end > 4 && tv->v[4].kind == TK_PUNCT &&
                    strcmp(tv->v[4].text, "*") == 0) {
                    min_params = (int)first;
                    max_params = INT_MAX;
                    di = 5;
                } else if (end < 5 || tv->v[4].kind != TK_NUMBER ||
                           !all_digits_str(tv->v[4].text)) {
                    diag_error_c("PP012", file, line,
                                 "%%%s parameter range must be MIN-MAX",
                                 dname);
                    sig_ok = false;
                } else {
                    unsigned long last = strtoul(tv->v[4].text, NULL, 10);
                    if (last > (unsigned long)INT_MAX) {
                        diag_error_c("PP011", file, line,
                                     "%%%s parameter count is too large",
                                     dname);
                        sig_ok = false;
                    } else if (first > last) {
                        diag_error_c("PP013", file, line,
                                     "invalid parameter range %lu-%lu in "
                                     "%%%s", first, last, dname);
                        sig_ok = false;
                    } else {
                        min_params = (int)first;
                        max_params = (int)last;
                        di = 5;
                        /* `1-2+`：区间 + 贪婪，`+` 是规格后缀而非默认值。
                         * smartalign 的 `%imacro align 1-2+.nolist` 靠它。 */
                        if (end > 5 && tv->v[5].kind == TK_PUNCT &&
                            strcmp(tv->v[5].text, "+") == 0) {
                            greedy = true;
                            di = 6;
                        }
                    }
                }
            } else if (end > 3 && tv->v[3].kind == TK_PUNCT &&
                       strcmp(tv->v[3].text, "+") == 0) {
                /* `MIN+`：贪婪，最后一个形参吸收剩余实参（ADR-0076 D2） */
                min_params = (int)first;
                max_params = INT_MAX;
                greedy = true;
                di = 4;
            } else if (end > 3) {
                diag_error_c("PP015", file, line,
                             "unexpected token after parameter count in "
                             "%%%s", dname);
                sig_ok = false;
            } else {
                min_params = (int)first;
                max_params = (int)first;
            }
            /* 默认值列表（可选）。贪婪宏的默认值无从生效，但仍然接受，
             * 与 nasm 一致（`%macro g 1+ 9` 合法）。 */
            if (sig_ok && end > di) {
                split_args(tv, di, end, &defaults);
                if (defaults.n > (size_t)(max_params - min_params)) {
                    diag_error_c("PP014", file, line,
                                 "too many default values in %%%s '%s' "
                                 "(at most %d)", dname, name,
                                 max_params - min_params);
                    sig_ok = false;
                }
            }
            macro_greedy = greedy;
        }
    }

    StrVec body;
    strvec_init(&body);
    static const char *const macro_opens[] = {"macro", "imacro", "rmacro",
                                              "irmacro"};
    if (!capture_block(pp, src, file, line, macro_opens, 4, "endmacro",
                       &body)) {
        strvec_free(&body);
        args_free(&defaults);
        return;
    }
    if (!sig_ok) {
        strvec_free(&body);
        args_free(&defaults);
        return;
    }

    Macro *m = macro_new(name, MK_MULTI, icase, max_params);
    m->recursive = recursive;
    m->min_params = min_params;
    m->max_params = max_params;
    m->greedy = macro_greedy;
    m->defaults = defaults.v;
    m->n_defaults = defaults.n;
    defaults.v = NULL;
    defaults.n = 0;
    m->lines = body.v;
    m->line_nos = body.ln;
    m->def_file = str_dup(file); /* 定义时生效的报告名（ADR-0098 D1） */
    m->def_off = pp->line_off;   /* 定义时的 %line 偏移，调用后再变也不影响附注 */
    m->n_lines = body.n;
    /* 所有权转移给宏，避免重复释放 */
    body.v = NULL;
    body.ln = NULL;
    body.n = 0;
    body.cap = 0;

    int conflict_min = 0;
    int conflict_max = 0;
    MsPutMultiResult res =
        ms_put_multi(pp->mmacros, m, &conflict_min, &conflict_max);
    if (res == MS_PUT_REPLACED) {
        diag_warn_c("PP023", file, line, "macro '%s' redefined", m->name);
    } else if (res == MS_PUT_OVERLAP) {
        diag_error_c("PP024", file, line,
                     "macro '%s' overload %d-%d overlaps existing definition "
                     "%d-%d",
                     m->name, m->min_params, m->max_params, conflict_min,
                     conflict_max);
        macro_free(m);
    } else if (res == MS_PUT_CASE_CONFLICT) {
        diag_error_c("PP025", file, line,
                     "macro '%s' overloads must agree on case sensitivity "
                     "(%%macro vs %%imacro)",
                     m->name);
        macro_free(m);
    }
}

/* %rep <count>：求值迭代次数并执行 %endrep 之前的正文 */
static void handle_rep(PP *pp, Src *src, const char *file, int line,
                       TokVec *tv, bool in_macro_body, int depth) {
    size_t end = tv->n;
    while (end > 1 && tok_is_comment(&tv->v[end - 1])) {
        end--;
    }
    TokVec sub;
    tv_slice(tv, 1, end, &sub);
    tv_strip_comments(&sub);
    bool ok = sub.n > 0;
    if (!ok) {
        diag_error_c("PP066", file, line, "expected expression in %%rep");
    } else {
        ok = pp_expand(pp, file, &sub, depth + 1);
    }
    int64_t count = 0;
    if (ok) {
        ok = expr_eval(&sub, 0, sub.n, &count, file);
    }
    tv_free(&sub);

    StrVec body;
    strvec_init(&body);
    static const char *const rep_opens[] = {"rep"};
    if (!capture_block(pp, src, file, line, rep_opens, 1, "endrep", &body)) {
        strvec_free(&body);
        return;
    }
    if (!ok) {
        strvec_free(&body);
        return;
    }
    if (count < 0) {
        diag_error_c("PP067", file, line, "negative iteration count in %%rep");
        strvec_free(&body);
        return;
    }
    /* 上限为 0 表示不限制（`%pragma limit rep 0`，实测 NASM 通过） */
    if (pp->max_rep > 0 && count > pp->max_rep) {
        diag_error_c("PP068", file, line,
                     "%%rep iteration count %lld exceeds limit %d",
                     (long long)count, pp->max_rep);
        strvec_free(&body);
        return;
    }
    if (depth >= pp->max_depth) {
        diag_error_c_at("PP033", file, line, tv_col(tv, 0),
                        "macro expansion depth exceeds %d (recursive macro?)",
                        pp->max_depth);
        strvec_free(&body);
        return;
    }

    size_t base = pp->n_cond;
    RepFrame rf;
    rf.prev = pp->rep;
    rf.exit = false;
    pp->rep = &rf;
    TraceFrame tf;
    tf.prev = pp->trace;
    tf.name = NULL;
    tf.file = file;
    tf.line = line;
    tf.col = tv_col(tv, 0);
    tf.def_file = NULL;  /* %rep 帧不产生 PP105 */
    tf.def_off = 0;
    tf.def_line = 0;
    tf.iteration = 0;
    /* ADR-0106 D2：总数在展开前就定了，写进帧里给链字段用。
     * `count` 是 int64，链里按 int 打印，超上限时钳位（max_rep 通常远小）。 */
    tf.iter_total = count > INT_MAX ? INT_MAX : (int)count;
    tf.single = false;
    pp->trace = &tf;
    for (int64_t i = 0; i < count && !rf.exit && !macro_exiting(pp); i++) {
        tf.iteration = (int)i + 1;
        Src bs;
        src_init_lines(&bs, body.v, body.ln, body.n, line, file);
        exec_source(pp, &bs, in_macro_body, depth + 1);
        src_destroy(&bs);
    }
    pp->trace = tf.prev;
    pp->rep = rf.prev;
    /* %exitrep/%exitmacro 属主动终止：本层循环内打开的未闭合条件帧
     * 被静默丢弃；正常结束后才检查并报告未闭合块。 */
    if (rf.exit || macro_exiting(pp) || pp->fatal) {
        pp->n_cond = base;
    } else {
        cond_check_base(pp, base);
    }
    strvec_free(&body);
}

/* 当前最内层多行宏帧：`%rep` 帧夹在中间时跳过去，让外层宏帧停在
 * 真正调用内层的那一行（ADR-0098 D1）。 */
static TraceFrame *active_macro_trace(PP *pp) {
    for (TraceFrame *f = pp->trace; f; f = f->prev) {
        if (!f->single && f->iteration <= 0 && f->def_file) {
            return f;
        }
    }
    return NULL;
}

static bool exec_source(PP *pp, Src *src, bool in_macro_body, int depth) {
    for (;;) {
        /* %fatal 立即终止全部处理 */
        if (pp->fatal) {
            break;
        }
        /* %exitrep/%exitmacro 立即结束所属行源 */
        if (pp->rep && pp->rep->exit) {
            break;
        }
        if (macro_exiting(pp)) {
            break;
        }
        int line_no = 0;
        char *text = NULL;
        if (!src_next(src, &line_no, &text)) {
            break;
        }
        /* `%line` 的报告偏移只作用于文件源（宏体行沿用定义处行号） */
        int shown = line_no;
        if (src->fp) {
            shown += pp->line_off;
        }
        pp->cur_path = src->file;
        int def_line = src->def_line_nums && src->ip > 0
                           ? src->def_line_nums[src->ip - 1]
                           : shown;
        /* ADR-0098：宏体每行的报告坐标同时喂给 PP105 与 `%line` 后缀。
         * 用定义时快照的 %line 偏移——调用点之后再改 %line 不应改写
         * 「定义处」（NASM 3.02 实测）。 */
        if (src->def_line_nums && src->ip > 0) {
            TraceFrame *tf = active_macro_trace(pp);
            if (tf) {
                tf->def_line = def_line + tf->def_off;
            }
        }
        exec_line(pp, src, pp->line_file ? pp->line_file : src->file, shown,
                  def_line, text, in_macro_body, depth);
        if (src->fp) {
            pp->line_off += pp->line_inc - 1;
        }
        free(text);
    }
    return true;
}

/* 执行一次内嵌包源码（ADR-0081 D2）。NASM 把 stdmac 当虚拟 include，
 * 包里的非定义行不进 -E 输出；这里临时换掉出口，宏定义副作用保留。 */
static bool pp_load_use_package(PP *pp, const UsePkg *pkg) {
    size_t nlines = 0;
    while (pkg->lines[nlines]) {
        nlines++;
    }
    FILE *sink = tmpfile();
    if (!sink) {
        diag_error_c("IO007", NULL, 0,
                     "cannot create temporary file for macro package");
        return false;
    }
    SBuf fname;
    sbuf_init(&fname);
    sbuf_puts(&fname, "<use:");
    sbuf_puts(&fname, pkg->name);
    sbuf_puts(&fname, ">");

    FILE  *save_out = pp->out;
    SBuf  *save_listing = pp->listing;
    bool   save_markers = pp->line_markers;
    bool   save_changed = pp->line_changed;
    bool   save_loading = pp->loading_package;
    int    save_line = pp->cur_line;
    const char *save_path = pp->cur_path;

    pp->out = sink;
    pp->listing = NULL;
    pp->line_markers = false;
    pp->loading_package = true;
    Src src;
    src_init_lines(&src, pkg->lines, NULL, nlines, 1, fname.data);
    exec_source(pp, &src, false, 0);
    src_destroy(&src);

    pp->out = save_out;
    pp->listing = save_listing;
    pp->line_markers = save_markers;
    pp->line_changed = save_changed;
    pp->loading_package = save_loading;
    pp->cur_line = save_line;
    pp->cur_path = save_path;
    sbuf_free(&fname);
    fclose(sink);
    return true;
}

/* %dnl 预扫描：剥离该记号起的全部内容；位于行首则整行无输出 */
static bool strip_dnl(PP *pp, TokVec *tv) {
    for (size_t i = 0; i < tv->n; i++) {
        if (tv->v[i].kind == TK_MREF &&
            strcasecmp(tv->v[i].text, "dnl") == 0) {
            if (i == 0) {
                return false;
            }
            tv_remove(tv, i, tv->n - i);
            pp->line_changed = true;
            break;
        }
    }
    return true;
}

/* 展开链（ADR-0064 D1/D2、ADR-0106 D2）：沿回溯帧**由内向外**，每帧一个
 * 引号字段。普通宏帧写宏名，多轮帧（`name` 为 NULL、`iteration > 0`）写
 * `"@<轮次>/<总轮数>"`；总数未知时只写 `"@<轮次>"`（ADR-0106 D2 的旧形态，
 * 手写标记与将来的循环构造走这一支）。
 * `@` 不是标识符字符，与宏名不会撞。超过 MARK_CHAIN_MAX 层写 `"..."`——
 * 递归宏可到 `--max-depth` 层，不截断会让标记行与清单行线性膨胀。
 * 顶层语句（无回溯帧）得到空串。 */
#define MARK_CHAIN_MAX 8

static void marker_chain_text(const PP *pp, SBuf *out) {
    size_t n = 0;
    for (const TraceFrame *f = pp->trace; f; f = f->prev) {
        if (f->iteration <= 0 && !f->name) {
            continue;
        }
        if (n == MARK_CHAIN_MAX) {
            sbuf_puts(out, " \"...\"");
            return;
        }
        if (n++) {
            sbuf_putc(out, ' ');
        }
        if (f->iteration > 0) {
            if (f->iter_total > 0) {
                sbuf_printf(out, "\"@%d/%d\"", f->iteration, f->iter_total);
            } else {
                sbuf_printf(out, "\"@%d\"", f->iteration);
            }
        } else {
            sbuf_printf(out, "\"%s\"", f->name);
        }
    }
}

/* ADR-0106 D1：链上每一层宏的**调用点**，写成 `"#at" "<文件>" "<行>"`。
 * 遍历条件必须与上面 marker_chain_text() 的**宏名分支逐字相同**
 * （`iteration > 0 || !name` 跳过），这样第 k 个 `#at` 严格对应链里第 k 个
 * 宏名——`lang_srcmark_parse()` 靠这个顺序配对，标记里不再重复写宏名。
 * `TraceFrame.file/line` 就是调用点：宏体各行的 line_no 都等于调用点行号
 * （见 invoke_multiline 的 src_init_lines(..., line, file)），所以宏体内再
 * 调宏时内层帧记的也是「外层调用点」，与源文件对得上。
 * 与 `#def` 一样不写截断标记：到上限停止追加，避免 lang 侧把它当宏名。 */
static void marker_at_text(const PP *pp, SBuf *out) {
    size_t n = 0;
    for (const TraceFrame *f = pp->trace; f; f = f->prev) {
        if (f->iteration > 0 || !f->name) {
            continue;
        }
        if (n == MARK_CHAIN_MAX) {
            return;
        }
        n++;
        sbuf_printf(out, " \"#at\" \"%s\" \"%d\"",
                    f->file ? f->file : "<unknown>",
                    f->line > 0 ? f->line : 1);
    }
}

/* ADR-0098：把当前输出行涉及的多行宏帧定义坐标附在链字段之后。
 * 顺序仍是 inner→outer（lang 侧打印附注时逆序），每个宏帧四个引号字段。
 * 这里不写截断标记——链字段已有 `"..."`，再写一个非三元组只会让
 * `lang_srcmark_parse()` 把它当宏名；到上限直接停止追加即可。 */
static void marker_defs_text(const PP *pp, SBuf *out) {
    size_t n = 0;
    for (const TraceFrame *f = pp->trace; f; f = f->prev) {
        if (f->single || f->iteration > 0 || !f->def_file || f->def_line <= 0) {
            continue;
        }
        if (n == MARK_CHAIN_MAX) {
            return;
        }
        n++;
        sbuf_printf(out, " \"#def\" \"%s\" \"%s\" \"%d\"", f->name,
                    f->def_file, f->def_line);
    }
}

/* --line-markers：输出行的源位置变化时先写出 %line 标记。
 * 展开链跟在位置之后（ADR-0064 D1）：`%line 7 "a.asm" "m" "@2" "outer"`
 * （标记里是裸宏名，`%` 由清单渲染时补）。
 * 去重键是「文件 + 行 + 整条链」（ADR-0064 D3）——同一 `%rep` 的两轮在
 * 文件、行、宏名上完全相同，只有链里的 `@1`/`@2` 不同，键不收链就会把
 * 第二轮算成第一轮；同一行调用两个宏同理。 */
/* 记录「当前输出行来自哪儿」。清单（-l）与 %line 共用这份状态。
 * 与 marker 的关键差别是**不去重**：清单要每一条语句的来源，而 %rep 同一行
 * 的两轮在文件/行/链上完全相同，去重会把第二轮吞掉（ADR-0070 D3）。 */
static void set_output_src(PP *pp, const char *file, int line) {
    const char *f = file ? file : "<unknown>";
    pp->src_line = line;
    if (!pp->src_file || strcmp(pp->src_file, f) != 0) {
        free(pp->src_file);
        pp->src_file = str_dup(f);
    }
    SBuf chain;
    sbuf_init(&chain);
    marker_chain_text(pp, &chain);
    const char *chain_text = chain.data ? chain.data : "";
    if (!pp->src_chain || strcmp(pp->src_chain, chain_text) != 0) {
        free(pp->src_chain);
        pp->src_chain = str_dup(chain_text);
    }
    sbuf_free(&chain);
}

/* 清单的一行（ADR-0070 D2）：行号 + 展开后语句原样；有展开链时行尾追加
 * `; <链>`。语句文本已经按 --whitespace / --empty-ws 渲染完，这里不二次
 * 规范化（D6）。空行不进清单——清单列的是「语句」，与 lang 侧一致。 */
static void listing_line(PP *pp, const char *text) {
    if (!pp->listing || !text || !text[0]) {
        return;
    }
    /* 文件切换要显式标出来：%include 之后行号从 1 重新开始，只有行号列
     * 会分不清是哪份文件（与 lang 清单打 `; section` 同一个道理）。 */
    const char *f = pp->src_file ? pp->src_file : "<unknown>";
    if (!pp->list_cur_file || strcmp(pp->list_cur_file, f) != 0) {
        sbuf_printf(pp->listing, "; file %s\n", f);
        free(pp->list_cur_file);
        pp->list_cur_file = str_dup(f);
    }
    sbuf_printf(pp->listing, "%5d  %s", pp->src_line, text ? text : "");
    if (pp->src_chain && pp->src_chain[0]) {
        sbuf_printf(pp->listing, "  ; %s", pp->src_chain);
    }
    sbuf_putc(pp->listing, '\n');
}

/* 跟踪 `bits N` / `[bits N]`：`%selbits()` 要靠它选参数（ADR-0077 D7）。
 * 只看语句头两个记号——真正的合法性由汇编器判，预处理器只记状态。 */
static void track_bits(PP *pp, const TokVec *tv) {
    size_t i = 0;
    bool bracket = false;
    if (i < tv->n && tv->v[i].kind == TK_PUNCT &&
        strcmp(tv->v[i].text, "[") == 0) {
        bracket = true;
        i++;
    }
    if (i + 1 >= tv->n) {
        return;
    }
    if (tv->v[i].kind != TK_IDENT || strcasecmp(tv->v[i].text, "bits") != 0) {
        return;
    }
    const Tok *n = &tv->v[i + 1];
    if (n->kind != TK_NUMBER) {
        return;
    }
    long v = strtol(n->text, NULL, 0);
    if (v != 16 && v != 32 && v != 64) {
        return;
    }
    if (bracket) {
        if (i + 2 >= tv->n || tv->v[i + 2].kind != TK_PUNCT ||
            strcmp(tv->v[i + 2].text, "]") != 0) {
            return;
        }
    }
    pp->bits = (int)v;
}

/* 跟踪裸 `section NAME [属性]`：`__?SECT?__` 报的是整段——NASM 的
 * `section` 宏用贪婪的 `1+`，实测 `section .text align=16` 得到的是
 * `[section .text align=16]` 而不是只有名字。
 * **方括号形式 `[section x]` 不更新**：NASM 那边它就是汇编指令、不走宏，
 * 这里照抄这条怪癖（ADR-0080 D5）。 */
static void track_section(PP *pp, const TokVec *tv) {
    size_t i = tv_first_significant(tv);
    if (i >= tv->n) {
        return;
    }
    if (tv->v[i].kind != TK_IDENT || strcasecmp(tv->v[i].text, "section") != 0) {
        return;
    }
    TokVec rest;
    tv_init(&rest);
    for (size_t k = i + 1; k < tv->n; k++) {
        if (tok_is_comment(&tv->v[k])) {
            break;
        }
        tv_push(&rest, tok_clone(&tv->v[k]));
    }
    if (rest.n == 0) {
        tv_free(&rest);
        return;
    }
    rest.v[0].sp_before = 0; /* 去掉 `section` 后面的那个空格 */
    rest.v[0].sp_count = 0;
    SBuf b;
    sbuf_init(&b);
    pp_render(&rest, pp->prefix, &b);
    free(pp->sect);
    pp->sect = sbuf_steal(&b);
    tv_free(&rest);
}

/* 写一条输出语句，并在开清单时同步记一行。 */
static void pp_write_line(PP *pp, const char *text) {
    fputs(text, pp->out);
    listing_line(pp, text);
    fputc('\n', pp->out);
}

static void mark_output_line(PP *pp, const char *file, int line) {
    if (!pp->line_markers && !pp->listing) {
        return;
    }
    set_output_src(pp, file, line);
    if (!pp->line_markers) {
        return;
    }
    SBuf defs;
    sbuf_init(&defs);
    marker_defs_text(pp, &defs);
    const char *defs_text = defs.data ? defs.data : "";
    const char *last_defs = pp->last_marker_defs ? pp->last_marker_defs : "";
    /* 调用点附注（ADR-0106 D1）也进去重键：同一行两次调用同一个单行宏时
     * 链完全相同，只有 `#at` 不同——不收它就会把第二处吞掉。 */
    SBuf ats;
    sbuf_init(&ats);
    marker_at_text(pp, &ats);
    const char *ats_text = ats.data ? ats.data : "";
    const char *last_ats = pp->last_marker_ats ? pp->last_marker_ats : "";
    if (pp->have_last_marker && pp->last_marker_line == pp->src_line &&
        pp->last_marker_file && strcmp(pp->last_marker_file, pp->src_file) == 0 &&
        pp->last_marker_chain && pp->src_chain &&
        strcmp(pp->last_marker_chain, pp->src_chain) == 0 &&
        strcmp(last_defs, defs_text) == 0 && strcmp(last_ats, ats_text) == 0) {
        sbuf_free(&defs);
        sbuf_free(&ats);
        return;
    }
    bool have_chain = pp->src_chain && pp->src_chain[0];
    if (have_chain || defs_text[0] != '\0' || ats_text[0] != '\0') {
        fprintf(pp->out, "%%line %d \"%s\" %s%s%s\n", pp->src_line,
                pp->src_file, have_chain ? pp->src_chain : "", ats_text,
                defs_text);
    } else {
        fprintf(pp->out, "%%line %d \"%s\"\n", pp->src_line, pp->src_file);
    }
    free(pp->last_marker_file);
    pp->last_marker_file = str_dup(pp->src_file ? pp->src_file : "");
    free(pp->last_marker_chain);
    pp->last_marker_chain = str_dup(pp->src_chain ? pp->src_chain : "");
    free(pp->last_marker_defs);
    pp->last_marker_defs = str_dup(defs_text);
    free(pp->last_marker_ats);
    pp->last_marker_ats = str_dup(ats_text);
    sbuf_free(&defs);
    sbuf_free(&ats);
    pp->have_last_marker = true;
    pp->last_marker_line = pp->src_line;
}

/* 该名字是否存在任意多行宏定义（先大小写敏感、再 i 变体） */
static bool has_multi_macro(PP *pp, const char *name) {
    return ms_find(pp->mmacros, name) != NULL ||
           ms_find_icase(pp->mmacros, name) != NULL;
}

/* 给本行词法记号盖上「定义处行号」。它与诊断用的 line 分开：
 * `__?LINE?__` 报定义处，`__LINE__`/回溯链仍报调用处（ADR-0080 D2）。 */
static void tag_def_line(TokVec *tv, int def_line) {
    for (size_t i = 0; i < tv->n; i++) {
        tv->v[i].def_line = def_line;
    }
}

/* `%use masm` 之后 `PTR`/`FLAT` 是表达式 token（ADR-0081 D7）。tatum 没有
 * 表达式 token 层，故在普通展开完成后做一次记号改写：
 * `dword ptr flat:foo` → `dword [foo]`，`flat:` 单独出现时删掉。
 * 只在 masm 包加载后生效，通用路径不受影响。 */
static bool masm_punct(const Tok *t, const char *s) {
    return t && t->kind == TK_PUNCT && strcmp(t->text, s) == 0;
}

static bool masm_mark(const Tok *t, const char *s) {
    return t && t->kind == TK_IDENT && strcmp(t->text, s) == 0;
}

static Tok masm_bracket(const char *s, const Tok *ref) {
    Tok t = {0};
    t.kind = TK_PUNCT;
    t.text = str_dup(s);
    t.line = ref->line;
    t.col = ref->col;
    t.sp_before = 1;
    t.sp_count = 1;
    return t;
}

static void masm_rewrite(PP *pp, TokVec *tv) {
    if (!pp->masm_loaded) {
        return;
    }
    bool changed = false;

    for (size_t i = 0; i + 1 < tv->n;) {
        if (masm_mark(&tv->v[i], "__tatum_masm_flat__") &&
            masm_punct(&tv->v[i + 1], ":")) {
            tv_remove(tv, i, 2);
            changed = true;
        } else {
            i++;
        }
    }

    for (size_t i = 0; i < tv->n;) {
        if (!masm_mark(&tv->v[i], "__tatum_masm_ptr__")) {
            i++;
            continue;
        }
        tv_remove(tv, i, 1);
        changed = true;
        if (i >= tv->n || masm_punct(&tv->v[i], "[")) {
            continue; /* SIZE [expr] 本身已是内存形式 */
        }
        size_t end = i;
        int depth = 0;
        while (end < tv->n) {
            const Tok *t = &tv->v[end];
            if (tok_is_comment(t)) {
                break;
            }
            if (masm_punct(t, "(") || masm_punct(t, "[")) {
                depth++;
            } else if (masm_punct(t, ")") || masm_punct(t, "]")) {
                if (depth > 0) {
                    depth--;
                }
            } else if (depth == 0 && masm_punct(t, ",")) {
                break;
            }
            end++;
        }
        if (end <= i) {
            continue;
        }
        TokVec one;
        tv_init(&one);
        Tok lb = masm_bracket("[", &tv->v[i]);
        tv_push(&one, lb);
        tv_insert(tv, i, &one);
        if (i + 1 < tv->n) {
            free(tv->v[i + 1].ws);
            tv->v[i + 1].ws = NULL;
            tv->v[i + 1].sp_before = 0;
            tv->v[i + 1].sp_count = 0;
        }
        tv_init(&one);
        Tok rb = masm_bracket("]", &tv->v[i]);
        rb.sp_before = 0;
        tv_push(&one, rb);
        tv_insert(tv, end + 1, &one);
        i = end + 2;
    }
    if (changed) {
        pp->line_changed = true;
    }
}

/* 只为 smartalign 记账 `$`/`$$`：宏体里的 `%assign` 在汇编之前就要 pad。
 * 覆盖 db/dw/dd/dq、res 系列、align、times、nop、jmp 这些宏体会发出的语句；
 * 不追求完整汇编器语义（ADR-0081 D7）。 */
static int pp_data_width(const char *s) {
    static const struct { const char *n; int w; } W[] = {
        {"db", 1}, {"resb", 1}, {"nop", 1},
        {"dw", 2}, {"resw", 2},
        {"dd", 4}, {"resd", 4}, {"float", 4},
        {"dq", 8}, {"resq", 8}, {"double", 8},
        {"jmp", 2}, {NULL, 0}
    };
    for (size_t i = 0; W[i].n; i++) {
        if (strcasecmp(s, W[i].n) == 0) {
            return W[i].w;
        }
    }
    return 0;
}

static bool pp_is_data_head(const Tok *t) {
    return t && t->kind == TK_IDENT && pp_data_width(t->text) > 0;
}

static void pp_track_location(PP *pp, const TokVec *tv) {
    if (!pp->use_loaded[1]) { /* smartalign 未加载 */
        return;
    }
    size_t head = tv_first_significant(tv);
    if (head >= tv->n) {
        return;
    }
    int64_t count = 1;
    if (tv->v[head].kind == TK_IDENT &&
        strcasecmp(tv->v[head].text, "times") == 0) {
        int depth = 0;
        size_t j = head + 1;
        for (; j < tv->n; j++) {
            const Tok *t = &tv->v[j];
            if (tok_is_comment(t)) {
                break;
            }
            if (masm_punct(t, "(") || masm_punct(t, "[")) {
                depth++;
            } else if (masm_punct(t, ")") || masm_punct(t, "]")) {
                if (depth > 0) {
                    depth--;
                }
            } else if (depth == 0 &&
                       (pp_is_data_head(t) || masm_punct(t, ","))) {
                break;
            }
        }
        TokVec e;
        tv_init(&e);
        for (size_t k = head + 1; k < j; k++) {
            tv_push(&e, tok_clone(&tv->v[k]));
        }
        pp_resolve_here(pp, &e);
        int64_t n = 0;
        if (e.n && expr_eval(&e, 0, e.n, &n, NULL)) {
            count = n > 0 ? n : 0;
        }
        tv_free(&e);
        head = j;
        if (head < tv->n && masm_punct(&tv->v[head], ",")) {
            head++;
        }
    }
    if (head >= tv->n || tv->v[head].kind != TK_IDENT) {
        return;
    }
    const char *name = tv->v[head].text;
    if (strcasecmp(name, "align") == 0 || strcasecmp(name, "alignb") == 0) {
        for (size_t j = head + 1; j < tv->n; j++) {
            if (tv->v[j].kind == TK_NUMBER) {
                int64_t n = strtoll(tv->v[j].text, NULL, 0);
                if (n > 0) {
                    pp->loc = ((pp->loc + n - 1) / n) * n;
                }
                break;
            }
        }
        return;
    }
    int width = pp_data_width(name);
    if (width == 0) {
        return;
    }
    int64_t items = 1;
    int depth = 0;
    for (size_t j = head + 1; j < tv->n; j++) {
        const Tok *t = &tv->v[j];
        if (tok_is_comment(t)) {
            break;
        }
        if (masm_punct(t, "(") || masm_punct(t, "[")) {
            depth++;
        } else if (masm_punct(t, ")") || masm_punct(t, "]")) {
            if (depth > 0) {
                depth--;
            }
        } else if (depth == 0 && masm_punct(t, ",")) {
            items++;
        }
    }
    pp->loc += count * items * width;
}

static bool exec_line(PP *pp, Src *src, const char *file, int line_no,
                      int def_line, const char *text, bool in_macro_body,
                      int depth) {
    TokVec tv;

    /* __LINE__ 预定义宏取当前执行的逻辑行号：宏体行沿用调用点行号 */
    pp->cur_line = line_no;

    /* 非活动区：只识别条件指令以跟踪嵌套，其余内容一律忽略且不报错 */
    if (!pp_active(pp)) {
        if (!pp_lex(pp, file, line_no, text, true, &tv)) {
            return true;
        }
        tag_def_line(&tv, def_line);
        /* 条件指令即使位于假分支也需代入宏参数：前面的 %if 为假后，
         * 后续 %elif 的条件仍要按本次调用的实参求值。 */
        size_t sig = tv_first_significant(&tv);
        CondKind kind;
        CondArg arg;
        if (sig < tv.n && tv.v[sig].kind == TK_MREF &&
            cond_lookup(tv.v[sig].text, &kind, &arg)) {
            if (sig > 0) {
                tv_remove(&tv, 0, sig);
            }
            if (in_macro_body) {
                TokVec sub;
                bool ok =
                    body_substitute(pp->mframe, &tv, file, line_no, &sub);
                tv_free(&tv);
                if (!ok) {
                    tv_free(&sub);
                    return true;
                }
                tv = sub;
            }
        }
        pp_cond_directive(pp, file, &tv);
        tv_free(&tv);
        return true;
    }

    if (!pp_lex(pp, file, line_no, text, false, &tv)) {
        return true; /* 诊断已报告，跳过本行 */
    }
    tag_def_line(&tv, def_line);

    pp->line_changed = false;

    if (in_macro_body) {
        TokVec sub;
        bool ok = body_substitute(pp->mframe, &tv, file, line_no, &sub);
        tv_free(&tv);
        if (!ok) {
            tv_free(&sub);
            return true;
        }
        tv = sub;
        pp->line_changed = true;
    }

    if (!strip_dnl(pp, &tv)) {
        tv_free(&tv);
        return true;
    }

    size_t sig = tv_first_significant(&tv);

    if (tv.n == 0) {
        /* 空行/纯空白行：文件行原样输出；宏体行输出空行 */
        mark_output_line(pp, file, line_no);
        if (!in_macro_body) {
            fputs(text, pp->out);
        }
        fputc('\n', pp->out);
        tv_free(&tv);
        return true;
    }

    /* 行首标签链后的多行宏调用：label1: label2: ... MACRO args
     * 每个标签按调用点单独成行输出，宏体随后展开；标签链仅限行首连续
     * 的 `IDENT:`（可接受 `::`）。 */
    if (sig < tv.n && tv.v[sig].kind == TK_IDENT && !tv.v[sig].no_expand) {
        size_t k = sig;
        bool have_label = false;
        for (;;) {
            if (k >= tv.n || tv.v[k].kind != TK_IDENT) {
                break;
            }
            if (k + 1 >= tv.n || tv.v[k + 1].kind != TK_PUNCT ||
                strcmp(tv.v[k + 1].text, ":") != 0) {
                break;
            }
            size_t next = k + 2;
            /* 接受 :: 形式 */
            if (next < tv.n && tv.v[next].kind == TK_PUNCT &&
                strcmp(tv.v[next].text, ":") == 0) {
                next++;
            }
            k = next;
            have_label = true;
        }
        if (have_label && k < tv.n && tv.v[k].kind == TK_IDENT &&
            !tv.v[k].no_expand && has_multi_macro(pp, tv.v[k].text)) {
            mark_output_line(pp, file, line_no);
            size_t start = 0;
            size_t p = sig;
            while (p < k) {
                size_t end = p + 2;
                if (end < tv.n && tv.v[end].kind == TK_PUNCT &&
                    strcmp(tv.v[end].text, ":") == 0) {
                    end++;
                }
                TokVec seg;
                tv_slice(&tv, start, end, &seg);
                /* 后续标签单独成行时从第 1 列开始 */
                if (start > 0 && seg.n > 0) {
                    seg.v[0].sp_before = false;
                }
                SBuf r;
                sbuf_init(&r);
                if (pp->whitespace_preserve) {
                    pp_render_preserve(&seg, pp->prefix, &r);
                } else {
                    pp_render(&seg, pp->prefix, &r);
                }
                if (r.data) {
                    pp_write_line(pp, r.data);
                } else {
                    pp_write_line(pp, "");
                }
                sbuf_free(&r);
                tv_free(&seg);
                start = end;
                p = end;
            }

            TokVec rest;
            tv_slice(&tv, k, tv.n, &rest);
            tv_strip_comments(&rest);
            invoke_multiline(pp, file, line_no, &rest, tv.v[k].text, depth);
            tv_free(&rest);
            tv_free(&tv);
            return true;
        }
    }

    if (sig < tv.n && tv.v[sig].kind == TK_MREF &&
        !mref_is_ctx_name(tv.v[sig].text)) {
        /* 指令行：注释对语义透明（指令行本身无输出）。
         * 行首是 `%$name`/`%$$name` 时不是指令，落到下面的展开路径
         * （ADR-0079 D2），否则 `%$val equ 7` 会被当成未知指令吞掉。 */
        if (sig > 0) {
            tv_remove(&tv, 0, sig);
        }
        tv_strip_comments(&tv);
        const char *dn = tv.v[0].text;
        if (strcasecmp(dn, "macro") == 0) {
            handle_macro_def(pp, src, file, line_no, &tv, false, false);
        } else if (strcasecmp(dn, "imacro") == 0) {
            handle_macro_def(pp, src, file, line_no, &tv, true, false);
        } else if (strcasecmp(dn, "rmacro") == 0) {
            handle_macro_def(pp, src, file, line_no, &tv, false, true);
        } else if (strcasecmp(dn, "irmacro") == 0) {
            handle_macro_def(pp, src, file, line_no, &tv, true, true);
        } else if (strcasecmp(dn, "rep") == 0) {
            handle_rep(pp, src, file, line_no, &tv, in_macro_body, depth);
        } else {
            pp_directive_depth(pp, file, &tv, depth);
        }
        tv_free(&tv);
        return true;
    }

    if (sig < tv.n && tv.v[sig].kind == TK_IDENT && !tv.v[sig].no_expand) {
        const char *name = tv.v[sig].text;
        if (has_multi_macro(pp, name)) {
            if (sig > 0) {
                tv_remove(&tv, 0, sig);
            }
            tv_strip_comments(&tv);
            invoke_multiline(pp, file, line_no, &tv, name, depth);
            tv_free(&tv);
            return true;
        }
    }

    if (pp_expand(pp, file, &tv, depth)) {
        masm_rewrite(pp, &tv);
        pp_track_location(pp, &tv);
        track_bits(pp, &tv);
        track_section(pp, &tv);
        mark_output_line(pp, file, line_no);
        if (!pp->line_changed && !in_macro_body &&
            !tv_has_discarded_comment(&tv)) {
            pp_write_line(pp, text); /* 快速路径：字节级恒等 */
        } else {
            SBuf r;
            sbuf_init(&r);
            if (pp->whitespace_preserve) {
                pp_render_preserve(&tv, pp->prefix, &r);
            } else {
                pp_render(&tv, pp->prefix, &r);
            }
            pp_write_line(pp, r.data ? r.data : "");
            sbuf_free(&r);
        }
    }
    tv_free(&tv);
    return true;
}

/* 执行一个已打开的输入流（文件或标准输入），不负责关闭 */
static void pp_do_stream(PP *pp, FILE *fp, const char *name) {
    size_t base = pp->n_cond;
    /* `%line` 的作用域是本文件：进来清零，出去把调用方的状态还回去
     * （`%include` 就是这样嵌套的，ADR-0078 D6） */
    int         save_off = pp->line_off;
    int         save_inc = pp->line_inc;
    char       *save_file = pp->line_file;
    const char *save_path = pp->cur_path;
    pp->line_off = 0;
    pp->line_inc = 1;
    pp->line_file = NULL;
    pp->cur_path = name;
    Src src;
    LexRules rules = pp_rules(pp);
    src_init_file(&src, fp, name, &rules, pp->read_buffer);
    exec_source(pp, &src, false, 0);
    src_destroy(&src);
    free(pp->line_file);
    pp->line_off = save_off;
    pp->line_inc = save_inc;
    pp->line_file = save_file;
    pp->cur_path = save_path;
    /* 条件块不得跨文件：本文件未闭合的 %if 在此报错并弹出；
     * %fatal 已终止处理时静默丢弃并保留栈一致。 */
    if (pp->fatal) {
        pp->n_cond = base;
    } else {
        cond_check_base(pp, base);
    }
}

static bool pp_do_file(PP *pp, const char *path) {
    FILE *fp = fopen(path, "r");
    if (!fp) {
        diag_error_c("IO006", NULL, 0, "cannot open input file '%s'", path);
        return false;
    }
    dep_add(pp, path);
    pp_do_stream(pp, fp, path);
    fclose(fp);
    return true;
}

bool pp_process_file(PP *pp, const char *path) {
    pp->include_depth = 0;
    if (!pp_do_file(pp, path)) {
        return false;
    }
    return diag_error_count() == 0;
}

bool pp_process_stream(PP *pp, FILE *fp, const char *name) {
    pp->include_depth = 0;
    pp_do_stream(pp, fp, name);
    return diag_error_count() == 0;
}

/* ================================================================
 * 命令行 -D 预定义
 * ================================================================ */

/* -D 宏名合法性：首字符遵循 lexer 的标识符起始规则，后续字符额外允许
 * ? 与 ~（与 lexer 的 is_id_char 保持一致）。 */
static bool is_ident_name(const char *s) {
    if (!*s) {
        return false;
    }
    char c = s[0];
    bool start_ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                    c == '_' || c == '.' || c == '@' || c == '$' || c == '#';
    if (!start_ok) {
        return false;
    }
    for (const char *p = s + 1; *p; p++) {
        c = *p;
        bool okc = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                   (c >= '0' && c <= '9') || c == '_' || c == '.' ||
                   c == '?' || c == '@' || c == '$' || c == '~' || c == '#';
        if (!okc) {
            return false;
        }
    }
    return true;
}

bool pp_define_cmdline(PP *pp, const char *def) {
    const char *eq = strchr(def, '=');
    char *name = eq ? str_dup_n(def, (size_t)(eq - def)) : str_dup(def);
    const char *value = eq ? eq + 1 : "1";

    if (!is_ident_name(name)) {
        diag_error_c("CL002", NULL, 0, "invalid macro name '%s' in -D option",
                     name);
        free(name);
        return false;
    }

    Macro *m = macro_new(name, MK_LAZY, false, 0);
    if (!pp_lex(pp, "<command-line>", 0, value, false, &m->body)) {
        macro_free(m);
        free(name);
        return false;
    }
    tv_strip_comments(&m->body);
    ms_put(pp->macros, m);
    free(name);
    return true;
}

/* ================================================================
 * 公共入口
 * ================================================================ */

/* 将路径转写为 Make 规则中的安全形式：反斜杠统一为 '/'，空格、'#' 与
 * 非盘符的 ':' 加反斜杠转义，'$' 转义为 '$$'。 */
static void dep_escape(const char *path, SBuf *out) {
    for (size_t i = 0; path[i]; i++) {
        char c = path[i];
        switch (c) {
        case '\\':
            sbuf_putc(out, '/');
            break;
        case ' ':
            sbuf_puts(out, "\\ ");
            break;
        case '#':
            sbuf_puts(out, "\\#");
            break;
        case '$':
            sbuf_puts(out, "$$");
            break;
        case ':':
            /* 保留 Windows 盘符后的冒号（C:/...），其余冒号转义 */
            if (i == 1 && ((path[0] >= 'A' && path[0] <= 'Z') ||
                           (path[0] >= 'a' && path[0] <= 'z'))) {
                sbuf_putc(out, ':');
            } else {
                sbuf_puts(out, "\\:");
            }
            break;
        default:
            sbuf_putc(out, c);
            break;
        }
    }
}

/* 无 -o 时由输入文件名推导依赖目标：取 basename，去掉最后一个扩展名
 * （不以 '.' 开头的部分），追加 ".o"。 */
static char *dep_default_target(const char *input) {
    const char *base = input;
    for (const char *p = input; *p; p++) {
        if (*p == '/' || *p == '\\') {
            base = p + 1;
        }
    }
    const char *dot = strrchr(base, '.');
    size_t len = (dot && dot != base) ? (size_t)(dot - base) : strlen(base);
    SBuf b;
    sbuf_init(&b);
    sbuf_putn(&b, base, len);
    sbuf_puts(&b, ".o");
    return sbuf_steal(&b);
}

/* 生成一条 Make 依赖规则："target: dep1 dep2\n" */
static void build_dep_rule(const PP *pp, const char *target, SBuf *out) {
    dep_escape(target, out);
    sbuf_putc(out, ':');
    for (size_t i = 0; i < pp->n_deps; i++) {
        sbuf_putc(out, ' ');
        dep_escape(pp->deps[i], out);
    }
    sbuf_putc(out, '\n');
}

/* 打开输出并初始化预处理器；input_name 只影响诊断与 %include 搜索。
 *
 * `sink` 非 NULL 时直接往它写，跳过「临时文件 + 成功后替换」的落盘逻辑
 * 与 `-M` 分支——调用方（`run_pipeline()`）负责关闭与回收。这条路径
 * 只用于「预处理结果喂给下一段」：用户可见的产物一律走 `output`。 */
static int run_stream_into(FILE *in, const char *input_name, const char *output,
                           FILE *sink, const TatumOptions *opt, int pass,
                           TatumPragmas *pragmas) {
    diag_reset();

    bool emit_deps = !sink && opt && opt->emit_dependencies != 0;
    if (emit_deps && !output &&
        (!input_name || strcmp(input_name, "<stdin>") == 0)) {
        diag_error_c("CL007", NULL, 0,
                     "dependency output requires an output file "
                     "when reading from standard input");
        return 1;
    }

    FILE *out = sink;
    char *temp_path = NULL;
    if (!sink) {
        out = stdout;
        if (emit_deps) {
            /* -M：预处理文本仅用于触发依赖收集，写入临时流后丢弃 */
            out = tmpfile();
            if (!out) {
                diag_error_c("IO007", NULL, 0, "cannot create temporary file");
                return 1;
            }
        } else if (output) {
            temp_path = outfile_temp_path(output);
            out = fopen(temp_path, "w");
            if (!out) {
                diag_error_c("IO003", NULL, 0, "cannot open output file '%s'", output);
                free(temp_path);
                return 1;
            }
        }
    }

    PP pp;
    pp_init(&pp, out);
    /* 标准宏族要报的构建期事实（ADR-0080 D1）：格式名与趟号。趟号由调用方
     * 给定——只预处理是 3，`asm` 流水线的第一段也按**终趟** 2 报，这样
     * `db __?PASS?__` 的字节与 NASM 的终趟一致。 */
    pp_set_output_format(&pp, opt ? tatum_format_name(opt->format) : "bin");
    pp_set_pass(&pp, pass);
    /* 会改产物的 `%pragma` 状态（ADR-0094 D6）：两段流水线里由第一段写、
     * 第二段读；只预处理时调用方传 NULL。 */
    pp_set_pragmas(&pp, pragmas);
    /* 预处理清单（ADR-0070）：先攒在内存里，成功后一次写出——预处理失败
     * 不留半个清单，也就没有清理临时文件的路径（D5）。 */
    const char *list_file = opt ? opt->list_file : NULL;
    SBuf        listing;
    sbuf_init(&listing);
    if (list_file) {
        pp.listing = &listing;
        sbuf_printf(&listing, "; tatum preprocessed listing for %s\n",
                    input_name && input_name[0] ? input_name : "<stdin>");
        sbuf_puts(&listing, "; frontend preproc\n");
    }
    if (opt) {
        if (opt->prefix) {
            pp.prefix = opt->prefix;
        }
        if (opt->comments && opt->n_comments > 0) {
            int n = opt->n_comments;
            if (n > TATUM_MAX_COMMENTS) {
                n = TATUM_MAX_COMMENTS;
            }
            for (int i = 0; i < n; i++) {
                pp.comments[i] = opt->comments[i];
            }
            pp.n_comments = n;
        } else if (opt->comment) {
            /* 仅改写首条行注释规则（库调用方的兼容入口） */
            int idx = -1;
            for (int i = 0; i < pp.n_comments; i++) {
                if (!pp.comments[i].is_block) {
                    idx = i;
                    break;
                }
            }
            if (idx < 0 && pp.n_comments < TATUM_MAX_COMMENTS) {
                idx = pp.n_comments++;
                memset(&pp.comments[idx], 0, sizeof pp.comments[idx]);
                pp.comments[idx].is_block = 0;
                pp.comments[idx].keep = 1;
            }
            if (idx >= 0) {
                pp.comments[idx].start[0] = opt->comment;
                pp.comments[idx].start[1] = '\0';
            }
        }
        pp.comment_keep_priority = opt->comment_keep_priority;
        pp.whitespace_preserve = opt->whitespace_preserve;
        pp.empty_ws_drop = opt->empty_ws_drop;
        pp.comment_nesting = opt->comment_nesting;
        pp.read_buffer = opt->read_buffer; /* 0 保持按行路径 */
        if (opt->max_depth > 0) {
            pp.max_depth = opt->max_depth;
        }
        if (opt->max_include > 0) {
            pp.max_include = opt->max_include;
        }
        if (opt->max_rep > 0) {
            pp.max_rep = opt->max_rep;
        }
        pp_set_include_dirs(&pp, opt->include_dirs, opt->n_include_dirs);
        pp.line_markers = opt->emit_line_markers != 0;
        for (int i = 0; i < opt->n_defines; i++) {
            pp_define_cmdline(&pp, opt->defines[i]);
        }
    }

    if (emit_deps && input_name && strcmp(input_name, "<stdin>") != 0) {
        /* 主输入文件本身也是依赖项；%include 另由 pp_do_file 记录 */
        dep_add(&pp, input_name);
    }
    bool ok = pp_process_stream(&pp, in, input_name);

    /* 依赖规则必须在 pp_destroy 之前生成（依赖列表属于 PP） */
    SBuf rule;
    sbuf_init(&rule);
    if (emit_deps && ok) {
        if (output) {
            build_dep_rule(&pp, output, &rule);
        } else {
            char *target = dep_default_target(input_name);
            build_dep_rule(&pp, target, &rule);
            free(target);
        }
    }

    pp_destroy(&pp);

    if (emit_deps) {
        (void)fclose(out); /* 预处理结果丢弃 */
        if (ok) {
            if (output) {
                temp_path = outfile_temp_path(output);
                FILE *df = fopen(temp_path, "w");
                if (!df) {
                    diag_error_c("IO003", NULL, 0, "cannot open output file '%s'",
                                 output);
                    ok = false;
                } else {
                    if (rule.len > 0 &&
                        fwrite(rule.data, 1, rule.len, df) != rule.len) {
                        diag_error_c("IO004", NULL, 0,
                                     "cannot write output file '%s'",
                                     output);
                        ok = false;
                    }
                    if (fclose(df) != 0) {
                        diag_error_c("IO004", NULL, 0,
                                     "cannot write output file '%s'",
                                     output);
                        ok = false;
                    }
                    if (ok && !outfile_commit(temp_path, output)) {
                        diag_error_c("IO004", NULL, 0,
                                     "cannot write output file '%s'",
                                     output);
                        ok = false;
                    }
                }
                if (!ok) {
                    remove(temp_path);
                }
                free(temp_path);
            } else if ((rule.len > 0 &&
                        fwrite(rule.data, 1, rule.len, stdout) != rule.len) ||
                       fflush(stdout) != 0) {
                diag_error_c("IO002", NULL, 0, "cannot write to standard output");
                ok = false;
            }
        }
        sbuf_free(&rule);
        sbuf_free(&listing);
        return ok ? 0 : 1;
    }
    sbuf_free(&rule);

    /* 中间流：不关闭（调用方还要读它），只确认写成功。清单与依赖在流水线
     * 里恒关，`listing` 因此不会非空。 */
    if (sink) {
        bool wrote = !ferror(out) && fflush(out) == 0;
        if (!wrote) {
            diag_error_c("IO004", NULL, 0,
                         "cannot write preprocessed intermediate for '%s'",
                         input_name ? input_name : "<stdin>");
        }
        sbuf_free(&listing);
        return (ok && wrote) ? 0 : 1;
    }

    if (output) {
        if (ferror(out)) {
            diag_error_c("IO004", NULL, 0, "cannot write output file '%s'", output);
            ok = false;
        }
        if (fclose(out) != 0) {
            diag_error_c("IO004", NULL, 0, "cannot write output file '%s'", output);
            ok = false;
        }
        /* 成功后才替换目标文件；失败时保留原有输出 */
        if (ok && !outfile_commit(temp_path, output)) {
            diag_error_c("IO004", NULL, 0, "cannot write output file '%s'", output);
            ok = false;
        }
        if (!ok) {
            remove(temp_path);
        }
        free(temp_path);
    } else if (fflush(out) != 0) {
        diag_error_c("IO002", NULL, 0, "cannot write to standard output");
        ok = false;
    }

    /* 清单在产物落盘成功之后才写（ADR-0070 D5）；"-" 走标准输出。 */
    if (ok && list_file) {
        const char *dst = strcmp(list_file, "-") == 0 ? NULL : list_file;
        if (!outfile_write_text(dst, listing.data ? listing.data : "",
                                listing.len)) {
            ok = false;
        }
    }
    sbuf_free(&listing);
    return ok ? 0 : 1;
}

/* 传统前端的常规入口：产物与清单按 output / list_file 落盘，行为与引入
 * 流水线之前完全一致。 */
static int run_stream(FILE *in, const char *input_name, const char *output,
                      const TatumOptions *opt) {
    return run_stream_into(in, input_name, output, NULL, opt, 3, NULL);
}

/* 两段串联（ADR-0071 D3）：预处理写进临时流，再交给 lang 阶段。
 * 中间流不落盘；第一段失败立即返回，不级联到汇编阶段（ADR-0039 D2）。 */
static int run_pipeline(FILE *in, const char *input_name, const char *output,
                        const TatumOptions *opt) {
    FILE *mid = tmpfile();
    if (!mid) {
        diag_error_c("IO007", NULL, 0, "cannot create temporary file");
        return 1;
    }

    /* 第一段：只做预处理。行标记恒开（ADR-0071 D4）——汇编清单与符号表的
     * 行号要回指源文件；清单属于汇编阶段，这里必须清空。 */
    TatumOptions pp_opt = *opt;
    pp_opt.frontend = TATUM_FRONTEND_PREPROC;
    pp_opt.emit_line_markers = 1;
    pp_opt.list_file = NULL;
    pp_opt.emit_dependencies = 0;
    pp_opt.emit_asm = 0;
    pp_opt.dump_tokens = 0;

    /* 第一段写、第二段读的 `%pragma` 状态（ADR-0094 D6）；两个阶段在同一个
     * 进程里，结构体放在栈上就够，不需要全局。 */
    TatumPragmas pragmas = {0};

    int rc = run_stream_into(in, input_name, NULL, mid, &pp_opt, 2, &pragmas);
    if (rc == 0 && fseek(mid, 0, SEEK_SET) != 0) {
        diag_error_c("IO005", NULL, 0, "cannot rewind the temporary file");
        rc = 1;
    }
    if (rc != 0) {
        fclose(mid);
        return rc;
    }

    /* 第二段：输入名仍是源文件——诊断与清单表头都按用户的视角写。 */
    TatumOptions ln_opt = *opt;
    ln_opt.frontend = TATUM_FRONTEND_LANG;
    rc = lang_run_stream(mid, input_name, output, &ln_opt, &pragmas);
    fclose(mid);
    return rc;
}

/* 按调用方配置创建并绑定诊断上下文；返回之前绑定的上下文。
 * 错误上限（ADR-0039 D6）：0 = 内置默认，-1 = 不限制，N > 0 = 上限。
 *
 * 上限只作用于 lang 前端。`%` 前端是逐行扫、逐行报，行循环不查
 * `diag_over_limit()`；若在这里给它设上限，达到上限后只是「不再打印」而
 * 处理还在继续，与终止说明 `stopping` 不符（ADR-0039 §5 把「% 前端接入
 * 上限」列为复审触发条件，本次不做）。 */
static Diag *bind_diag(const TatumOptions *opt, Diag *d) {
    int max_errors = opt ? opt->max_errors : 0;
    DiagSuppressStatus bad = DIAG_SUPPRESS_OK;
    const char *bad_spec = NULL;
    DiagWarnStatus bad_warn = DIAG_WARN_OK;
    const char *bad_warn_spec = NULL;

    diag_init(d, opt ? (DiagSink)opt->diag_sink : NULL,
              opt ? opt->diag_user : NULL);

    /* 抑制表（ADR-0057）：先收进 Diag，非法规格等 bind 之后再报，
     * 否则诊断会落到 fallback sink 上。 */
    if (opt && opt->suppress) {
        for (int i = 0; i < opt->n_suppress; i++) {
            DiagSuppressStatus st = diag_add_suppress(d, opt->suppress[i]);
            if (st != DIAG_SUPPRESS_OK && bad == DIAG_SUPPRESS_OK) {
                bad = st;
                bad_spec = opt->suppress[i];
            }
        }
    }

    /* 警告提升（ADR-0100 D5）：库调用方给非法规格时报 CL023，但不阻断
     * 运行；与抑制规格的既有口径一致。 */
    if (opt && opt->warn_error) {
        diag_set_warn_error_all(d, 1);
    }
    if (opt && opt->warn_error_specs) {
        for (int i = 0; i < opt->n_warn_error_specs; i++) {
            const char *spec = opt->warn_error_specs[i];
            int demote = spec && spec[0] == '-';
            DiagWarnStatus st = diag_add_warn_op(d, demote ? spec + 1 : spec,
                                                 demote ? 0 : 1);
            if (st != DIAG_WARN_OK && bad_warn == DIAG_WARN_OK) {
                bad_warn = st;
                bad_warn_spec = spec;
            }
        }
    }

    Diag *prev;
    if (!opt || opt->frontend == TATUM_FRONTEND_PREPROC) {
        prev = diag_bind(d);
    } else {
        if (max_errors == 0) {
            max_errors = TATUM_DEFAULT_MAX_ERRORS;
        } else if (max_errors < 0) {
            max_errors = 0; /* 不限制 */
        }
        diag_set_max_errors(d, max_errors);
        prev = diag_bind(d);
    }

    /* 库调用方给的规格非法：报错但继续（错误计数令退出码为 1）。 */
    if (bad == DIAG_SUPPRESS_IS_ERROR) {
        diag_error_c("CL017", NULL, 0,
                     "suppress '%s': error codes cannot be suppressed",
                     bad_spec);
    } else if (bad == DIAG_SUPPRESS_FULL) {
        diag_error_c("CL019", NULL, 0,
                     "too many suppress specs (limit %d)",
                     DIAG_MAX_SUPPRESS);
    } else if (bad != DIAG_SUPPRESS_OK) {
        diag_error_c("CL018", NULL, 0, "invalid suppress spec '%s'",
                     bad_spec);
    }
    if (bad_warn == DIAG_WARN_FULL) {
        diag_error_c("CL023", NULL, 0,
                     "too many warning specs (limit %d)",
                     (int)TATUM_MAX_SUPPRESS);
    } else if (bad_warn != DIAG_WARN_OK) {
        diag_error_c("CL023", NULL, 0,
                     "invalid warning spec '%s' (expected a warning code or prefix)",
                     bad_warn_spec ? bad_warn_spec : "");
    }
    return prev;
}

/* 收尾：按需输出抑制统计（ADR-0059 D5），再解绑。汇总必须发生在解绑
 * 之前——它读的是本次运行绑定的那个 Diag 上的计数。 */
static void finish_diag(Diag *prev, const TatumOptions *opt) {
    if (opt && opt->show_suppressed) {
        diag_report_suppressed();
    }
    diag_unbind(prev);
}

int tatum_run_file(const char *input, const char *output,
                   const TatumOptions *opt) {
    Diag diag;
    Diag *prev = bind_diag(opt, &diag);
    if (input && output && outfile_same(input, output)) {
        diag_error_c("CL010", NULL, 0, "input and output are the same file '%s'",
                     output);
        finish_diag(prev, opt);
        return 1;
    }
    FILE *in = fopen(input, "r");
    if (!in) {
        diag_error_c("IO006", NULL, 0, "cannot open input file '%s'", input);
        finish_diag(prev, opt);
        return 1;
    }
    int rc;
    switch (opt ? opt->frontend : TATUM_FRONTEND_PREPROC) {
    case TATUM_FRONTEND_LANG:
        rc = lang_run_stream(in, input, output, opt, NULL);
        break;
    case TATUM_FRONTEND_ASM:
        rc = run_pipeline(in, input, output, opt);
        break;
    default:
        rc = run_stream(in, input, output, opt);
        break;
    }
    fclose(in);
    finish_diag(prev, opt);
    return rc;
}

int tatum_run_stream(FILE *input, const char *input_name, const char *output,
                     const TatumOptions *opt) {
    Diag diag;
    Diag *prev = bind_diag(opt, &diag);
    const char *name = input_name ? input_name : "<stdin>";
    int         rc;
    switch (opt ? opt->frontend : TATUM_FRONTEND_PREPROC) {
    case TATUM_FRONTEND_LANG:
        rc = lang_run_stream(input, name, output, opt, NULL);
        break;
    case TATUM_FRONTEND_ASM:
        rc = run_pipeline(input, name, output, opt);
        break;
    default:
        rc = run_stream(input, name, output, opt);
        break;
    }
    finish_diag(prev, opt);
    return rc;
}
