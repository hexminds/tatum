#include "preproc.h"

#include "compat.h"
#include "diag.h"
#include "expr.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ================================================================
 * PP 生命周期
 * ================================================================ */

void pp_init(PP *pp, FILE *out) {
    pp->macros = ms_new();
    pp->include_dirs = NULL;
    pp->n_include_dirs = 0;
    pp->prefix = '%';
    pp->out = out;
    pp->include_depth = 0;
    pp->line_changed = false;
    pp->exp_stack = NULL;
    pp->n_exp = 0;
    pp->cap_exp = 0;
}

void pp_destroy(PP *pp) {
    ms_free(pp->macros);
    free(pp->exp_stack);
    pp->exp_stack = NULL;
    pp->n_exp = 0;
    pp->cap_exp = 0;
}

void pp_set_include_dirs(PP *pp, const char *const *dirs, int n) {
    pp->include_dirs = dirs;
    pp->n_include_dirs = n;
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
            fprintf(stderr, "tatum: out of memory\n");
            exit(2);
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

static void render_token(const Tok *t, char prefix, SBuf *out) {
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
    default:
        sbuf_puts(out, t->text);
        break;
    }
}

void pp_render(const TokVec *tv, char prefix, SBuf *out) {
    for (size_t i = 0; i < tv->n; i++) {
        const Tok *t = &tv->v[i];
        if (i == 0) {
            /* 行首空白按首记号列号原样保留 */
            if (t->sp_before) {
                for (int k = 1; k < t->col; k++) {
                    sbuf_putc(out, ' ');
                }
            }
        } else if (t->sp_before) {
            sbuf_putc(out, ' ');
        }
        render_token(t, prefix, out);
    }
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

/* 从 tv[lparen]（"(" 记号）解析实参列表。
 * 逗号在顶层（圆括号深度 1 且不在花括号内）切分；
 * 花括号用于分组，自身被剥离。
 * 成功时 *end_out 置为闭括号之后的位置。 */
static bool parse_args(PP *pp, const char *file, TokVec *tv, size_t lparen,
                       size_t *end_out, ArgList *out) {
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
                    fprintf(stderr, "tatum: out of memory\n");
                    exit(2);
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
        diag_error(file, tv->v[lparen].line,
                   "unterminated macro argument list");
        tv_free(&cur);
        args_free(out);
        return false;
    }

    /* "()" 视为 0 个参数，否则尾部内容（含空）构成最后一个参数 */
    if (have_any) {
        if (out->n == cap) {
            size_t ncap = cap ? cap * 2 : 4;
            TokVec *nv = (TokVec *)realloc(out->v, ncap * sizeof(TokVec));
            if (!nv) {
                fprintf(stderr, "tatum: out of memory\n");
                exit(2);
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
static void substitute_args(const Macro *m, const ArgList *args,
                            const Tok *calltok, TokVec *out) {
    tv_init(out);
    for (size_t i = 0; i < m->body.n; i++) {
        const Tok *bt = &m->body.v[i];
        if (bt->kind == TK_PARAM) {
            if (bt->index == 0) {
                Tok t;
                t.kind = TK_NUMBER;
                char buf[24];
                snprintf(buf, sizeof buf, "%llu",
                         (unsigned long long)args->n);
                t.text = str_dup(buf);
                t.line = calltok->line;
                t.col = bt->col;
                t.sp_before = bt->sp_before;
                t.index = 0;
                tv_push(out, t);
            } else {
                const TokVec *a = &args->v[bt->index - 1];
                for (size_t k = 0; k < a->n; k++) {
                    Tok c = tok_clone(&a->v[k]);
                    if (k == 0) {
                        c.sp_before = bt->sp_before;
                        c.col = bt->col;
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
    render_token(&tv->v[i - 1], pp->prefix, &merged);
    render_token(&tv->v[i + 1], pp->prefix, &merged);
    char *text = sbuf_steal(&merged);

    int line = tv->v[i].line;
    int col = tv->v[i - 1].col;
    int sp = tv->v[i - 1].sp_before;

    TokVec mt;
    bool ok = lex_line(file, line, text, pp->prefix, &mt);
    free(text);
    if (!ok) {
        return false;
    }
    if (mt.n > 0) {
        mt.v[0].sp_before = sp;
        mt.v[0].col = col;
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

bool pp_expand(PP *pp, const char *file, TokVec *tv, int depth) {
    if (depth > PP_MAX_DEPTH) {
        diag_error(file, tv->n > 0 ? tv->v[0].line : 0,
                   "macro expansion depth exceeds %d (recursive macro?)",
                   PP_MAX_DEPTH);
        return false;
    }

    size_t i = 0;
    while (i < tv->n) {
        Tok *t = &tv->v[i];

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

        if (t->kind == TK_IDENT) {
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

/* 展开 tv[pos] 处的宏调用。成功时 *next_i 为重扫描位置。 */
static bool expand_macro_at(PP *pp, const char *file, TokVec *tv, size_t pos,
                            const Macro *m, int depth, size_t *next_i) {
    const Tok *calltok = &tv->v[pos];
    size_t end = pos + 1; /* 调用占用的记号区间 [pos, end) */
    TokVec repl;
    tv_init(&repl);

    if (m->nparams == 0) {
        if (m->kind == MK_NUM) {
            Tok t;
            t.kind = TK_NUMBER;
            char buf[24];
            snprintf(buf, sizeof buf, "%lld", (long long)m->value);
            t.text = str_dup(buf);
            t.line = calltok->line;
            t.col = calltok->col;
            t.sp_before = calltok->sp_before;
            t.index = 0;
            tv_push(&repl, t);
        } else {
            tv_clone(&repl, &m->body);
        }
    } else {
        /* 有参宏：要求紧邻无空格的 "("，否则按字面量保留 */
        if (pos + 1 >= tv->n || tv->v[pos + 1].kind != TK_PUNCT ||
            strcmp(tv->v[pos + 1].text, "(") != 0 ||
            tv->v[pos + 1].sp_before) {
            *next_i = pos + 1;
            return true;
        }
        ArgList args;
        if (!parse_args(pp, file, tv, pos + 1, &end, &args)) {
            return false;
        }
        if (args.n != (size_t)m->nparams) {
            diag_error(file, calltok->line,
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
        substitute_args(m, &args, calltok, &repl);
        args_free(&args);
    }

    /* 行首空白/列号继承 */
    if (repl.n > 0) {
        repl.v[0].sp_before = calltok->sp_before;
        repl.v[0].col = calltok->col;
    }

    /* 防自递归：展开替换体期间本宏保持压栈 */
    exp_push(pp, m);
    bool ok = pp_expand(pp, file, &repl, depth + 1);
    exp_pop(pp);
    if (!ok) {
        tv_free(&repl);
        return false;
    }

    size_t repl_n = repl.n;
    tv_remove(tv, pos, end - pos);
    tv_insert(tv, pos, &repl);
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
            if (tm && tm->nparams > 0 && !exp_in_progress(pp, tm) &&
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

/* 处理 %define 全家桶（define/xdefine/idefine/ixdefine/assign/iassign） */
static void handle_define(PP *pp, const char *file, TokVec *tv,
                          MacroKind kind, bool icase) {
    const char *dname = tv->v[0].text;
    int line = tv->v[0].line;

    if (tv->n < 2 || tv->v[1].kind != TK_IDENT) {
        diag_error(file, line, "%%%s requires a macro name", dname);
        return;
    }
    const char *name = tv->v[1].text;

    /* 紧邻无空格的参数列表（名字仅作计数校验） */
    int nparams = 0;
    int paren_decl = 0;
    size_t bi = 2;
    if (bi < tv->n && tv->v[bi].kind == TK_PUNCT &&
        strcmp(tv->v[bi].text, "(") == 0 && !tv->v[bi].sp_before) {
        paren_decl = 1;
        bi++;
        bool expect_name = true;
        for (;; bi++) {
            if (bi >= tv->n || tv->v[bi].kind == TK_COMMENT) {
                diag_error(file, line,
                           "unterminated parameter list in %%%s", dname);
                return;
            }
            Tok *t = &tv->v[bi];
            if (t->kind == TK_PUNCT && strcmp(t->text, ")") == 0) {
                if (expect_name && nparams > 0) {
                    diag_error(file, line,
                               "expected parameter name in %%%s", dname);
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
                diag_error(file, line,
                           "expected ',' or ')' in parameter list");
                return;
            }
            if (t->kind != TK_IDENT) {
                diag_error(file, line,
                           "expected parameter name in %%%s", dname);
                return;
            }
            nparams++;
            expect_name = false;
        }
    }

    /* 构建宏体：丢弃注释与 %dnl 之后的内容；%N 转为 TK_PARAM */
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
        if (t->kind == TK_MREF && all_digits_str(t->text)) {
            long idx = strtol(t->text, NULL, 10);
            if (idx > nparams) {
                diag_error(file, t->line,
                           "parameter %%%ld out of range in macro '%s' "
                           "(%d parameter(s))",
                           idx, name, nparams);
                tv_free(&body);
                return;
            }
            Tok p;
            p.kind = TK_PARAM;
            p.text = str_dup(t->text);
            p.line = t->line;
            p.col = t->col;
            p.sp_before = t->sp_before;
            p.index = (int)idx;
            tv_push(&body, p);
            continue;
        }
        tv_push(&body, tok_clone(t));
    }

    Macro *m = macro_new(name, kind, icase, nparams);
    m->paren_decl = paren_decl;
    tv_free(&m->body);
    m->body = body;

    if (kind == MK_EAGER) {
        /* %xdefine：定义时展开 */
        if (!pp_expand(pp, file, &m->body, 0)) {
            macro_free(m);
            return;
        }
    } else if (kind == MK_NUM) {
        /* %assign：展开后求值，仅存数值 */
        if (!pp_expand(pp, file, &m->body, 0)) {
            macro_free(m);
            return;
        }
        int64_t val;
        if (!expr_eval(&m->body, 0, m->body.n, &val, file)) {
            macro_free(m);
            return;
        }
        m->value = val;
        tv_free(&m->body);
        tv_init(&m->body);
    }

    if (ms_put(pp->macros, m)) {
        diag_warn(file, line, "macro '%s' redefined", name);
    }
}

static void handle_undef(PP *pp, const char *file, TokVec *tv) {
    int line = tv->v[0].line;
    if (tv->n < 2 || tv->v[1].kind != TK_IDENT) {
        diag_error(file, line, "%%undef requires a macro name");
        return;
    }
    if (!ms_remove(pp->macros, tv->v[1].text)) {
        diag_warn(file, line, "macro '%s' is not defined", tv->v[1].text);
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

/* 搜索顺序：当前文件目录 → -I 目录 */
static char *find_include(PP *pp, const char *cur_file, const char *name) {
    char *dir = dir_of(cur_file);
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

static void handle_include(PP *pp, const char *file, TokVec *tv) {
    int line = tv->v[0].line;
    if (tv->n < 2 || tv->v[1].kind != TK_STRING) {
        diag_error(file, line, "%%include requires a quoted file name");
        return;
    }
    const char *raw = tv->v[1].text;
    size_t len = strlen(raw);
    if (len < 2) {
        diag_error(file, line, "%%include requires a quoted file name");
        return;
    }
    char *name = str_dup_n(raw + 1, len - 2); /* 去引号 */

    if (pp->include_depth >= PP_MAX_INCLUDE) {
        diag_error(file, line, "%%include nesting exceeds %d levels",
                   PP_MAX_INCLUDE);
        free(name);
        return;
    }
    char *path = find_include(pp, file, name);
    if (!path) {
        diag_error(file, line, "include file '%s' not found", name);
        free(name);
        return;
    }
    pp->include_depth++;
    pp_do_file(pp, path);
    pp->include_depth--;
    free(path);
    free(name);
}

/* 若首记号为指令则处理并返回 true（未知指令报错并消费），否则返回 false */
bool pp_directive(PP *pp, const char *file, TokVec *tv) {
    Tok *d = &tv->v[0];
    if (d->kind != TK_MREF) {
        return false;
    }
    const char *name = d->text;

    if (strcasecmp(name, "define") == 0) {
        handle_define(pp, file, tv, MK_LAZY, false);
    } else if (strcasecmp(name, "xdefine") == 0) {
        handle_define(pp, file, tv, MK_EAGER, false);
    } else if (strcasecmp(name, "idefine") == 0) {
        handle_define(pp, file, tv, MK_LAZY, true);
    } else if (strcasecmp(name, "ixdefine") == 0) {
        handle_define(pp, file, tv, MK_EAGER, true);
    } else if (strcasecmp(name, "assign") == 0) {
        handle_define(pp, file, tv, MK_NUM, false);
    } else if (strcasecmp(name, "iassign") == 0) {
        handle_define(pp, file, tv, MK_NUM, true);
    } else if (strcasecmp(name, "undef") == 0) {
        handle_undef(pp, file, tv);
    } else if (strcasecmp(name, "include") == 0) {
        handle_include(pp, file, tv);
    } else {
        diag_error(file, d->line, "unknown directive '%s%s'",
                   pp->prefix == '%' ? "%" : "?", name);
    }
    return true;
}

/* ================================================================
 * 行处理与文件处理
 * ================================================================ */

/* 读取一个逻辑行（以 \ 结尾的物理行续接）。
 * *cur 为已读物理行数（会按本次读取数递增）；*start 返回逻辑行起始行号。
 * 返回 false 表示 EOF（out 为空）。 */
static bool read_logical_line(FILE *fp, SBuf *out, int *cur, int *start) {
    out->len = 0;
    if (out->data) {
        out->data[0] = '\0';
    }
    *start = *cur + 1;

    char buf[4096];
    bool first = true;

    for (;;) {
        /* 读一个物理行（超长行分段追加） */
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

        /* 剥 \n 与 \r */
        while (out->len > 0 &&
               (out->data[out->len - 1] == '\n' ||
                out->data[out->len - 1] == '\r')) {
            out->data[--out->len] = '\0';
        }

        if (eof) {
            /* 文件末尾无换行：若什么都没读到则 EOF */
            if (first && out->len == 0) {
                return false;
            }
            return true;
        }

        /* 续行：末尾是 \ */
        if (out->len > 0 && out->data[out->len - 1] == '\\') {
            out->data[--out->len] = '\0';
            first = false;
            continue;
        }
        return true;
    }
}

static void process_line(PP *pp, const char *file, int line_no,
                         const char *text) {
    TokVec tv;
    if (!lex_line(file, line_no, text, pp->prefix, &tv)) {
        return; /* 诊断已报告，跳过本行 */
    }

    pp->line_changed = false;

    /* %dnl 预扫描：剥离该记号起的全部内容；位于行首则整行无输出 */
    for (size_t i = 0; i < tv.n; i++) {
        if (tv.v[i].kind == TK_MREF &&
            strcasecmp(tv.v[i].text, "dnl") == 0) {
            if (i == 0) {
                tv_free(&tv);
                return;
            }
            tv_remove(&tv, i, tv.n - i);
            pp->line_changed = true;
            break;
        }
    }

    if (tv.n == 0) {
        /* 空行/纯空白行：原样输出 */
        fputs(text, pp->out);
        fputc('\n', pp->out);
        tv_free(&tv);
        return;
    }

    if (tv.v[0].kind == TK_MREF) {
        /* 指令行：无输出 */
        pp_directive(pp, file, &tv);
        tv_free(&tv);
        return;
    }

    if (pp_expand(pp, file, &tv, 0)) {
        if (!pp->line_changed) {
            fputs(text, pp->out); /* 快速路径：字节级恒等 */
        } else {
            SBuf r;
            sbuf_init(&r);
            pp_render(&tv, pp->prefix, &r);
            if (r.data) {
                fputs(r.data, pp->out);
            }
            sbuf_free(&r);
        }
        fputc('\n', pp->out);
    }
    tv_free(&tv);
}

static bool pp_do_file(PP *pp, const char *path) {
    FILE *fp = fopen(path, "r");
    if (!fp) {
        diag_error(NULL, 0, "cannot open input file '%s'", path);
        return false;
    }

    SBuf line;
    sbuf_init(&line);
    int cur = 0;
    for (;;) {
        int start;
        if (!read_logical_line(fp, &line, &cur, &start)) {
            break;
        }
        process_line(pp, path, start, line.data ? line.data : "");
    }
    sbuf_free(&line);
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

/* ================================================================
 * 命令行 -D 预定义
 * ================================================================ */

static bool is_ident_name(const char *s) {
    if (!*s) {
        return false;
    }
    for (const char *p = s; *p; p++) {
        char c = *p;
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
        diag_error(NULL, 0, "invalid macro name '%s' in -D option", name);
        free(name);
        return false;
    }

    Macro *m = macro_new(name, MK_LAZY, false, 0);
    if (!lex_line("<command-line>", 0, value, pp->prefix, &m->body)) {
        macro_free(m);
        free(name);
        return false;
    }
    ms_put(pp->macros, m);
    free(name);
    return true;
}

/* ================================================================
 * 公共入口
 * ================================================================ */

int tatum_run_file(const char *input, const char *output,
                   const TatumOptions *opt) {
    diag_reset();

    FILE *out = stdout;
    if (output) {
        out = fopen(output, "w");
        if (!out) {
            diag_error(NULL, 0, "cannot open output file '%s'", output);
            return 1;
        }
    }

    PP pp;
    pp_init(&pp, out);
    if (opt) {
        if (opt->prefix) {
            pp.prefix = opt->prefix;
        }
        pp_set_include_dirs(&pp, opt->include_dirs, opt->n_include_dirs);
        for (int i = 0; i < opt->n_defines; i++) {
            pp_define_cmdline(&pp, opt->defines[i]);
        }
    }

    bool ok = pp_process_file(&pp, input);

    pp_destroy(&pp);
    if (output) {
        fclose(out);
    } else {
        fflush(out);
    }
    return ok ? 0 : 1;
}
