#include "preproc_internal.h"

/* preproc_expand.c: 宏实参解析与代入、展开引擎、宏解析与回溯帧。 */


/* 包依赖的 NASM 内建 token（ADR-0081 D4）。名字仍按标准宏的
 * `__?…?__` 拼写，大小写敏感；`stdmac` 存函数种类/特殊值种类。 */
const char *const PP_FLOATIZE_NAMES[] = {
    "float8", "float16", "bfloat16", "float32", "float64",
    "float80m", "float80e", "float128l", "float128h", NULL
};

const char *const PP_FLOAT_SPECIAL_NAMES[] = {
    "Infinity", "infinity", "NaN", "nan", "QNaN", "qnan", "SNaN", "snan", NULL
};

const char *const PP_ILOG2_NAMES[] = {
    "ilog2e", "ilog2w", "ilog2f", "ilog2c", NULL
};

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

void args_free(ArgList *a) {
    for (size_t i = 0; i < a->n; i++) {
        tv_free(&a->v[i]);
    }
    free(a->v);
    a->v = NULL;
    a->n = 0;
}

void strvec_init(StrVec *sv) {
    sv->v = NULL;
    sv->ln = NULL;
    sv->n = 0;
    sv->cap = 0;
}

void strvec_push(StrVec *sv, char *line, int line_no) {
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

void strvec_free(StrVec *sv) {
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


/* 从 tv[lparen]（"(" 记号）解析实参列表。
 * 逗号在顶层（圆括号深度 1 且不在花括号内）切分；
 * 花括号用于分组，自身被剥离。
 * 成功时 *end_out 置为闭括号之后的位置。 */
bool parse_args(PP *pp, const char *file, TokVec *tv, size_t lparen,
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
bool expand_str_op(PP *pp, const char *file, TokVec *tv, size_t *pi,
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


/* ---------------- 上下文局部名 `%$name` / `%$$name`（ADR-0079） ------------- */

/* 记号是否为「`%` + 若干净美元 + 名字」形态。只有 `$` 没有名字
 * （`%$`、`%$$`）时是字面输出，不算上下文名。 */
bool mref_is_ctx_name(const char *s) {
    size_t k = 0;
    while (s[k] == '$') {
        k++;
    }
    return k > 0 && s[k] != '\0';
}


/* 解析上下文名：k 个 `$` = 从栈顶往下数第 k 层。
 * 返回目标下标；出错返回 -1（已报码）。*bare 给出不含 `$` 的名字。 */
long ctx_resolve(PP *pp, const char *file, const Tok *t,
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
void push_num_repl(TokVec *repl, const Tok *calltok, int64_t v) {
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

bool all_digits_str(const char *s) {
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
void pp_resolve_here(PP *pp, TokVec *tv) {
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


/* 解析别名链，拿到真正承载宏体的那一项（成环或目标缺失返回 NULL）。 */
const Macro *macro_resolve(const PP *pp, const char *name) {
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
bool handle_mref_bracket(PP *pp, const char *file, TokVec *tv,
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

bool tokvs_equal(const TokVec *a, const TokVec *b, bool icase) {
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
