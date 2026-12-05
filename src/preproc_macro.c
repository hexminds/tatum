#include "preproc_internal.h"

/* preproc_macro.c: 多行宏执行、%rep、%push/%pop/%repl、%stacksize/%arg/%local、%rotate。 */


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

void handle_local(PP *pp, const char *file, TokVec *tv) {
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
void handle_rotate(PP *pp, const char *file, TokVec *tv) {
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


/* 当前宏是否已被 %exitmacro 终止 */
bool macro_exiting(const PP *pp) {
    return pp->mframe && pp->mframe->exit;
}

void handle_exitmacro(PP *pp, const char *file, TokVec *tv) {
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
void handle_push(PP *pp, const char *file, TokVec *tv) {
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

void handle_pop(PP *pp, const char *file, TokVec *tv) {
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
void handle_repl(PP *pp, const char *file, TokVec *tv) {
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
void handle_stacksize(PP *pp, const char *file, TokVec *tv) {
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
void handle_arg(PP *pp, const char *file, TokVec *tv) {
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
void split_args(const TokVec *tv, size_t begin, size_t end,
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
bool body_substitute(const MacroFrame *mf, const TokVec *in,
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
void invoke_multiline(PP *pp, const char *file, int line, TokVec *tv,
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
    src_init_lines(&body, (const char *const *)mf.body.v, NULL, mf.body.n,
                   line, file);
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
void handle_macro_def(PP *pp, Src *src, const char *file, int line,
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
void handle_rep(PP *pp, Src *src, const char *file, int line,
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
        src_init_lines(&bs, (const char *const *)body.v, body.ln, body.n,
                       line, file);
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
TraceFrame *active_macro_trace(PP *pp) {
    for (TraceFrame *f = pp->trace; f; f = f->prev) {
        if (!f->single && f->iteration <= 0 && f->def_file) {
            return f;
        }
    }
    return NULL;
}


/* 该名字是否存在任意多行宏定义（先大小写敏感、再 i 变体） */
bool has_multi_macro(PP *pp, const char *name) {
    return ms_find(pp->mmacros, name) != NULL ||
           ms_find_icase(pp->mmacros, name) != NULL;
}


/* 给本行词法记号盖上「定义处行号」。它与诊断用的 line 分开：
 * `__?LINE?__` 报定义处，`__LINE__`/回溯链仍报调用处（ADR-0080 D2）。 */
void tag_def_line(TokVec *tv, int def_line) {
    for (size_t i = 0; i < tv->n; i++) {
        tv->v[i].def_line = def_line;
    }
}
