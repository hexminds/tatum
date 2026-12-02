#include "preproc_internal.h"

/* preproc_string.c: 字符串工具、%defstr/%deftok/%strcat/%strlen/%substr 与预处理器函数。 */


/* ================================================================
 * 字符串工具（%defstr/%deftok/%strcat/%strlen/%substr/%str 共用）
 * ================================================================ */

/* 取出字符串字面量的内容（去掉两侧引号）。语义与数据上下文一致
 * （ADR-0069）：单/双引号不处理转义、反引号处理 NASM 全集；唯一实现在
 * src/quote.c。
 *
 * 解码失败时报 PP075 并返回 NULL——调用方必须中止当前指令，否则后续的
 * 长度/下标检查会派生第二条诊断（ADR-0039 D3）。 */
char *string_decode(const char *file, const Tok *t, size_t *len_out) {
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
char *string_encode(const char *data, size_t len) {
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
void stringize_tokens(const TokVec *tv, char prefix, SBuf *out) {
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
void define_str_macro(PP *pp, const char *file, int line,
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

static int64_t pf_lim_rep(const PP *pp) { return pp->max_rep; }

static int64_t pf_lim_depth(const PP *pp) { return pp->max_depth; }

static int64_t pf_lim_include(const PP *pp) { return pp->max_include; }

const struct PpLimit PP_LIMITS[3] = {
    {"rep", pf_lim_rep, TATUM_DEFAULT_MAX_REP},
    {"macro-levels", pf_lim_depth, TATUM_DEFAULT_MAX_DEPTH},
    {"include", pf_lim_include, TATUM_DEFAULT_MAX_INCLUDE},
};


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
void handle_defstr(PP *pp, const char *file, TokVec *tv, bool icase) {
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
void handle_deftok(PP *pp, const char *file, TokVec *tv, bool icase) {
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
void handle_strcat(PP *pp, const char *file, TokVec *tv) {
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
void handle_strlen(PP *pp, const char *file, TokVec *tv) {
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
void handle_substr(PP *pp, const char *file, TokVec *tv) {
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
void pf_fix_lead(TokVec *out, size_t from, const Tok *at) {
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
void pf_fix_lead_empty(TokVec *tv, size_t pos, int sp_before) {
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

const struct PpFuncEntry *ppfunc_lookup(const char *name) {
    for (size_t i = 0; i < sizeof PP_FUNCS / sizeof PP_FUNCS[0]; i++) {
        if (strcasecmp(name, PP_FUNCS[i].name) == 0) {
            return &PP_FUNCS[i];
        }
    }
    return NULL;
}

bool ppfunc_expand(PP *pp, const char *file, TokVec *tv, size_t *pi,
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
