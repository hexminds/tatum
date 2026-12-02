#include "preproc_internal.h"

/* preproc_string.c: 字符串工具、%defstr/%deftok/%strcat/%strlen/%substr。 */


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

