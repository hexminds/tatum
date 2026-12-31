/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "lang_exec_internal.h"

#include "lang_float_expr.h"
#include "lang_vocab.h"

/* lang_exec_macro.c: 宏定义校验/注册、实参绑定、展开帧与回溯。 */

/* ADR-0278 D1：浮点绑定的替换文本。负值拆成 '-' 标点 + 正字面量，与词法
 * 对源文件里 `-1.5` 的切分一致；-0.0 因此保号（'-' + `0.0`）。 */
static void tb_push_float(TokBuf *b, double v, int line, int col) {
    char buf[40];
    size_t n = lang_float_format(v, buf, sizeof buf);

    (void)n;
    if (buf[0] == '-') {
        tb_push(b, LANG_TOK_PUNCT, "-", line, col);
        tb_push(b, LANG_TOK_FLOAT, buf + 1, line, col);
    } else {
        tb_push(b, LANG_TOK_FLOAT, buf, line, col);
    }
}

/* ================================================================
 * 操作数类别分类器（ADR-0243 D2）
 * ================================================================ */

static bool tok_is_punct(const LangTok *t, const char *text) {
    return t->kind == LANG_TOK_PUNCT && strcmp(t->text, text) == 0;
}

/* 纯语法形状判定：只看记号类别与只读寄存器表，不分配、不报诊断。
 * REG 单记号寄存器名；MEM `[expr]` / `sreg:[expr]`（括号须配对到末尾）；
 * IMM 非空且无方括号/逗号、不以段寄存器 `:` 前缀开头；其余 NONE。 */
LangOperandClass lang_operand_classify(const LangTok *v, size_t n) {
    size_t start = 0;

    if (!v || n == 0) {
        return LANG_OPERAND_NONE;
    }
    if (n == 1 && v[0].kind == LANG_TOK_IDENT && lang_is_register(v[0].text)) {
        return LANG_OPERAND_REG;
    }
    if (n >= 2 && v[0].kind == LANG_TOK_IDENT && tok_is_punct(&v[1], ":") &&
        lang_is_segment_register(v[0].text)) {
        start = 2;
    }
    if (start + 2 < n && tok_is_punct(&v[start], "[") && tok_is_punct(&v[n - 1], "]")) {
        int depth = 0;
        bool balanced = true;
        for (size_t k = start; k < n; k++) {
            if (tok_is_punct(&v[k], "[")) {
                depth++;
            } else if (tok_is_punct(&v[k], "]")) {
                depth--;
                if (depth < 0 || (depth == 0 && k != n - 1)) {
                    balanced = false;
                    break;
                }
            }
        }
        if (balanced && depth == 0) {
            return LANG_OPERAND_MEM;
        }
    }
    if (start > 0) {
        return LANG_OPERAND_NONE; /* 段寄存器 ':' 前缀后不是合法内存操作数 */
    }
    for (size_t k = 0; k < n; k++) {
        if (tok_is_punct(&v[k], "[") || tok_is_punct(&v[k], "]") || tok_is_punct(&v[k], ",")) {
            return LANG_OPERAND_NONE;
        }
    }
    return LANG_OPERAND_IMM;
}

/* ================================================================
 * 展开栈
 * ================================================================ */

bool push_frame(Exec *ex, const char *name, bool is_expr, int line, int col) {
    if (ex->n_stack >= (size_t)ex->max_depth) {
        SBuf chain;
        sbuf_init(&chain);
        for (size_t i = 0; i < ex->n_stack; i++) {
            if (i) {
                sbuf_puts(&chain, " -> ");
            }
            sbuf_puts(&chain, ex->stack[i].name);
        }
        if (ex->n_stack) {
            sbuf_puts(&chain, " -> ");
        }
        sbuf_puts(&chain, name);
        bool ok = exec_fail(ex, line, col, "EX023", "%s expansion depth exceeds limit %d: %s",
                            is_expr ? "expression" : "macro", ex->max_depth,
                            chain.data ? chain.data : "");
        sbuf_free(&chain);
        return ok;
    }
    if (ex->n_stack == ex->cap_stack) {
        size_t ncap = ex->cap_stack ? ex->cap_stack * 2 : 16;
        ex->stack = (CallFrame *)exec_xrealloc(ex->stack, ncap * sizeof *ex->stack);
        ex->cap_stack = ncap;
    }
    ex->stack[ex->n_stack].name = name;
    ex->stack[ex->n_stack].file = ex->file;
    ex->stack[ex->n_stack].line = line;
    ex->stack[ex->n_stack].col = col;
    ex->stack[ex->n_stack].is_expr = is_expr;
    ex->n_stack++;
    return true;
}

void pop_frame(Exec *ex) {
    if (ex->n_stack > 0) {
        ex->n_stack--;
    }
}

void exec_trace(void *user) {
    Exec *ex = (Exec *)user;
    for (size_t i = ex->n_stack; i > 0; i--) {
        const CallFrame *f = &ex->stack[i - 1];
        diag_note_c_at("EX015", f->file, f->line, f->col, "in expansion of %s '%s'",
                       f->is_expr ? "#expr" : "#macro", f->name);
    }
    for (size_t i = ex->n_inc_stack; i > 0; i--) {
        const IncludeFrame *f = &ex->inc_stack[i - 1];
        diag_note_c_at("EX058", f->file, f->line, f->col,
                       f->is_import ? "imported from '%s'" : "included from '%s'", f->file);
    }
    /* ADR-0098：exec 借用 trace 槽期间也要输出 `%line` 的 `#def` 附注。 */
    lang_srdefs_trace();
}

/* ================================================================
 * 记号替换
 * ================================================================ */

/* ADR-0261 D1：识别普通语句记号流中的 `#ident(...)` / `#sym(...)`，把
 * 各部件经当前作用域替换后校验（标识符或非负整数，首部件必须是标识符），
 * 再合成单个 IDENT 记号。`*pi` 指向 `#`（META）；成功时推进到右括号。
 * 失败时已上报诊断并返回 false。 */
static bool subst_ident_sym(Exec *ex, Scope *scope, TokBuf *b, const LangTok *in, size_t n,
                            size_t *pi, bool *changed) {
    const size_t i = *pi;
    const bool hygienic = strcmp(in[i + 1].text, "ident") == 0;
    const int line = in[i].line;
    const int col = in[i].col;

    if (hygienic && ex->mctx == NULL) {
        return exec_fail(ex, line, col, "EX072", "'#ident' is only allowed inside a '#macro' body");
    }

    /* 定位与 `(`（i+2）配对的 `)`。 */
    size_t close = 0;
    int depth = 0;
    bool found = false;
    for (size_t k = i + 2; k < n; k++) {
        if (in[k].kind == LANG_TOK_PUNCT) {
            if (strcmp(in[k].text, "(") == 0) {
                depth++;
            } else if (strcmp(in[k].text, ")") == 0) {
                depth--;
                if (depth == 0) {
                    close = k;
                    found = true;
                    break;
                }
            }
        }
    }
    if (!found) {
        return exec_fail(ex, line, col, "EX073", "unterminated '#%s' argument list",
                         in[i + 1].text);
    }

    SBuf name;
    sbuf_init(&name);
    if (hygienic) {
        sbuf_printf(&name, "..@%lu.", ex->mctx->serial);
    }

    size_t nparts = 0;
    size_t pos = i + 3; /* `(` 之后第一个记号 */
    while (pos < close) {
        size_t pe = pos;
        int pdepth = 0;
        while (pe < close) {
            if (in[pe].kind == LANG_TOK_PUNCT) {
                if (strcmp(in[pe].text, "(") == 0) {
                    pdepth++;
                } else if (strcmp(in[pe].text, ",") == 0 && pdepth == 0) {
                    break;
                } else if (strcmp(in[pe].text, ")") == 0 && pdepth > 0) {
                    pdepth--;
                }
            }
            pe++;
        }
        if (pe == pos) {
            sbuf_free(&name);
            return exec_fail(ex, line, col, "EX073", "empty argument in '#%s'", in[i + 1].text);
        }

        LangTok *part = NULL;
        size_t part_n = 0;
        if (!subst_tokens(ex, scope, &in[pos], pe - pos, &part, &part_n, NULL)) {
            sbuf_free(&name);
            return false;
        }
        const bool ok_kind =
            part_n == 1 && (part[0].kind == LANG_TOK_IDENT || part[0].kind == LANG_TOK_NUMBER);
        if (!ok_kind) {
            lang_toklist_free(part, part_n);
            sbuf_free(&name);
            return exec_fail(ex, line, col, "EX073",
                             "argument %zu of '#%s' must be a single identifier or "
                             "non-negative integer",
                             nparts + 1, in[i + 1].text);
        }
        if (nparts == 0 && part[0].kind != LANG_TOK_IDENT) {
            lang_toklist_free(part, part_n);
            sbuf_free(&name);
            return exec_fail(ex, line, col, "EX073",
                             "first argument of '#%s' must be an identifier", in[i + 1].text);
        }
        if (part[0].kind == LANG_TOK_NUMBER) {
            int64_t iv = 0;
            if (!lang_parse_int(part[0].text, &iv) || iv < 0) {
                lang_toklist_free(part, part_n);
                sbuf_free(&name);
                return exec_fail(ex, line, col, "EX073",
                                 "argument %zu of '#%s' must be a non-negative integer", nparts + 1,
                                 in[i + 1].text);
            }
            sbuf_printf(&name, "%lld", (long long)iv);
        } else {
            sbuf_puts(&name, part[0].text);
        }
        lang_toklist_free(part, part_n);
        if (name.len > 255) {
            sbuf_free(&name);
            return exec_fail(ex, line, col, "EX076", "synthesized identifier exceeds 255 bytes");
        }

        nparts++;
        if (pe < close && in[pe].kind == LANG_TOK_PUNCT && strcmp(in[pe].text, ",") == 0) {
            if (pe + 1 == close) {
                sbuf_free(&name);
                return exec_fail(ex, line, col, "EX073", "trailing comma in '#%s'", in[i + 1].text);
            }
            pos = pe + 1;
        } else {
            break; /* pe == close，无更多部件 */
        }
    }

    if (nparts == 0) {
        sbuf_free(&name);
        return exec_fail(ex, line, col, "EX073", "'#%s' requires at least one argument",
                         in[i + 1].text);
    }

    tb_push(b, LANG_TOK_IDENT, name.data ? name.data : "", line, col);
    sbuf_free(&name);
    if (changed) {
        *changed = true;
    }
    *pi = close;
    return true;
}

/* 把记号流按当前作用域重写一遍。changed 非 NULL 时置位「确实发生过
 * 替换」——exec_raw 用它在零改动时直接别名 AST 切片（ADR-0038 D3）。 */
bool subst_tokens(Exec *ex, Scope *scope, const LangTok *in, size_t n, LangTok **out, size_t *out_n,
                  bool *changed) {
    TokBuf b;

    memset(&b, 0, sizeof b);
    b.pool = ex->pool;
    for (size_t i = 0; i < n; i++) {
        const LangTok *t = &in[i];
        if (t->kind == LANG_TOK_META && i + 2 < n && in[i + 1].kind == LANG_TOK_IDENT &&
            in[i + 2].kind == LANG_TOK_PUNCT && strcmp(in[i + 2].text, "(") == 0 &&
            (strcmp(in[i + 1].text, "ident") == 0 || strcmp(in[i + 1].text, "sym") == 0)) {
            if (!subst_ident_sym(ex, scope, &b, in, n, &i, changed)) {
                tb_free(&b);
                return false;
            }
            continue;
        }
        if (t->kind == LANG_TOK_IDENT && i + 1 < n && in[i + 1].kind == LANG_TOK_SCOPE) {
            /* Qualified `alias::NAME` reference (ADR-0241 D3.3): resolve an exported #const. */
            if (i + 2 >= n || in[i + 2].kind != LANG_TOK_IDENT) {
                tb_free(&b);
                return exec_fail(ex, t->line, t->col, "EX063", "expected identifier after '::'");
            }
            if (i + 3 < n && in[i + 3].kind == LANG_TOK_SCOPE) {
                tb_free(&b);
                return exec_fail(ex, t->line, t->col, "EX063",
                                 "transitive namespace access is not allowed");
            }
            const char *member = in[i + 2].text;
            ImportMod *m = scope_lookup_alias(scope, t->text);
            if (!m) {
                tb_free(&b);
                return exec_fail(ex, t->line, t->col, "EX063", "unknown namespace alias '%s'",
                                 t->text);
            }
            const Binding *mb = module_find_const(m, member);
            if (!mb) {
                tb_free(&b);
                return exec_fail(ex, t->line, t->col, "EX063", "unknown exported constant '%s::%s'",
                                 t->text, member);
            }
            if (mb->val.kind == LVAL_STR) {
                SBuf q;
                sbuf_init(&q);
                sbuf_putc(&q, '"');
                sbuf_putn(&q, mb->val.str, mb->val.str_len);
                sbuf_putc(&q, '"');
                tb_push(&b, LANG_TOK_STRING, q.data ? q.data : "", t->line, t->col);
                sbuf_free(&q);
            } else if (mb->val.kind == LVAL_FLOAT) {
                tb_push_float(&b, mb->val.f, t->line, t->col);
            } else {
                char tmp[32];
                snprintf(tmp, sizeof tmp, "%lld", (long long)mb->val.i);
                tb_push(&b, LANG_TOK_NUMBER, tmp, t->line, t->col);
            }
            if (changed) {
                *changed = true;
            }
            i += 2;
            continue;
        }
        /* ADR-0276 D2: `sizeof(Name)` is a macro-layer builtin; in operand
         * position it is replaced by the struct size (equivalent to
         * `Name.__size__`). A name that is not a defined struct passes through
         * unchanged and is handled by the assembler as before. */
        if (t->kind == LANG_TOK_IDENT && strcmp(t->text, "sizeof") == 0 && i + 1 < n &&
            tok_is_punct(&in[i + 1], "(")) {
            size_t depth = 0;
            size_t close = 0;
            bool found = false;

            for (size_t k = i + 1; k < n; k++) {
                if (in[k].kind != LANG_TOK_PUNCT) {
                    continue;
                }
                if (tok_is_punct(&in[k], "(")) {
                    depth++;
                } else if (tok_is_punct(&in[k], ")")) {
                    depth--;
                    if (depth == 0) {
                        close = k;
                        found = true;
                        break;
                    }
                }
            }
            if (found && close == i + 3 && in[i + 2].kind == LANG_TOK_IDENT) {
                const LangStructInfo *info = struct_find(ex, in[i + 2].text);
                if (info) {
                    char tmp[32];
                    snprintf(tmp, sizeof tmp, "%lld", (long long)info->size);
                    tb_push(&b, LANG_TOK_NUMBER, tmp, t->line, t->col);
                    if (changed) {
                        *changed = true;
                    }
                    i = close;
                    continue;
                }
            }
        }
        /* ADR-0276 D2: a dotted qualified name `A.b.c` is one scope key. A hit
         * replaces the whole span by its value. A miss consumes nothing: the
         * first segment then takes the ordinary single-identifier path below,
         * so a macro parameter followed by `.name` still substitutes exactly as
         * it did before qualified names existed. */
        if (t->kind == LANG_TOK_IDENT && i + 2 < n && tok_is_punct(&in[i + 1], ".") &&
            in[i + 2].kind == LANG_TOK_IDENT) {
            const char **parts = NULL;
            size_t n_parts = 0, cap = 0;
            size_t last = i;
            SBuf key;
            const Binding *qd = NULL;

            for (;;) {
                if (n_parts == cap) {
                    size_t ncap = cap ? cap * 2 : 4;
                    const char **np = (const char **)realloc(parts, ncap * sizeof *np);
                    if (!np) {
                        free(parts);
                        diag_oom();
                    }
                    parts = np;
                    cap = ncap;
                }
                parts[n_parts++] = in[last].text;
                if (last + 2 < n && tok_is_punct(&in[last + 1], ".") &&
                    in[last + 2].kind == LANG_TOK_IDENT) {
                    last += 2;
                    continue;
                }
                break;
            }
            sbuf_init(&key);
            exec_qualified_key(&key, parts, n_parts);
            qd = scope_lookup(scope, key.data ? key.data : "");
            bool hit = qd && (qd->val.kind == LVAL_INT || qd->val.kind == LVAL_STR ||
                              qd->val.kind == LVAL_FLOAT);

            if (hit) {
                if (qd->val.kind == LVAL_INT) {
                    char tmp[32];
                    snprintf(tmp, sizeof tmp, "%lld", (long long)qd->val.i);
                    tb_push(&b, LANG_TOK_NUMBER, tmp, t->line, t->col);
                } else if (qd->val.kind == LVAL_FLOAT) {
                    tb_push_float(&b, qd->val.f, t->line, t->col);
                } else {
                    SBuf q;
                    sbuf_init(&q);
                    sbuf_putc(&q, '"');
                    sbuf_putn(&q, qd->val.str, qd->val.str_len);
                    sbuf_putc(&q, '"');
                    tb_push(&b, LANG_TOK_STRING, q.data ? q.data : "", t->line, t->col);
                    sbuf_free(&q);
                }
                if (changed) {
                    *changed = true;
                }
                i = last;
            }
            sbuf_free(&key);
            free(parts);
            if (hit) {
                continue;
            }
            /* Miss: fall through to the single-identifier path with the first segment. */
        }
        if (t->kind != LANG_TOK_IDENT) {
            tb_push_clone(&b, t, t->line, t->col);
            continue;
        }
        const Binding *bd = scope_lookup(scope, t->text);
        if (!bd) {
            tb_push_clone(&b, t, t->line, t->col);
            continue;
        }
        switch (bd->val.kind) {
        case LVAL_INT: {
            char tmp[32];
            snprintf(tmp, sizeof tmp, "%lld", (long long)bd->val.i);
            tb_push(&b, LANG_TOK_NUMBER, tmp, t->line, t->col);
            if (changed) {
                *changed = true;
            }
            break;
        }
        case LVAL_FLOAT:
            tb_push_float(&b, bd->val.f, t->line, t->col);
            if (changed) {
                *changed = true;
            }
            break;
        case LVAL_TOKENS:
            for (size_t j = 0; j < bd->val.n_toks; j++) {
                tb_push_clone(&b, &bd->val.toks[j], t->line, t->col);
            }
            if (changed) {
                *changed = true;
            }
            break;
        case LVAL_NAME:
        case LVAL_LOCAL:
            tb_push(&b, LANG_TOK_IDENT, bd->val.text, t->line, t->col);
            if (changed) {
                *changed = true;
            }
            break;
        case LVAL_IMPORT:
            /* An alias on its own is not a token substitute; keep the identifier. */
            tb_push_clone(&b, t, t->line, t->col);
            break;
        case LVAL_STR: {
            /* ADR-0261 D2: 以带引号原文替换，lang_asm 数据指令与字面量
             * 字符串一致消费。 */
            SBuf q;
            sbuf_init(&q);
            sbuf_putc(&q, '"');
            sbuf_putn(&q, bd->val.str, bd->val.str_len);
            sbuf_putc(&q, '"');
            tb_push(&b, LANG_TOK_STRING, q.data ? q.data : "", t->line, t->col);
            sbuf_free(&q);
            if (changed) {
                *changed = true;
            }
            break;
        }
        case LVAL_STMT:
            tb_free(&b);
            return exec_fail(ex, t->line, t->col, "EX031",
                             "statement parameter '%s' cannot be used inside "
                             "a statement",
                             t->text);
        default:
            tb_free(&b);
            return exec_fail(ex, t->line, t->col, "EX032", "'%s' cannot be substituted as tokens",
                             t->text);
        }
    }
    *out = b.v;
    *out_n = b.n;
    return true;
}

LocalDecl *exec_decl_find(LocalDecl *v, size_t n, const char *name) {
    for (size_t i = 0; i < n; i++) {
        if (strcmp(v[i].name, name) == 0) {
            return &v[i];
        }
    }
    return NULL;
}

static bool is_macro_param(const LangStmt *def, const char *name) {
    for (size_t i = 0; i < def->u.macro_def.n_params; i++) {
        if (strcmp(def->u.macro_def.params[i].name, name) == 0) {
            return true;
        }
    }
    return false;
}

static bool collect_decls(Exec *ex, const LangStmt *def, const LangStmtList *list, DeclVec *dv) {
    for (size_t i = 0; i < list->n; i++) {
        const LangStmt *st = list->v[i];
        switch (st->kind) {
        case LANG_STMT_LOCAL:
            for (size_t j = 0; j < st->u.local.n_names; j++) {
                const char *name = st->u.local.names[j];
                if (is_macro_param(def, name)) {
                    return exec_fail(ex, st->line, st->col, "EX033",
                                     "local '%s' conflicts with a parameter", name);
                }
                if (exec_decl_find(dv->v, dv->n, name)) {
                    return exec_fail(ex, st->line, st->col, "EX034", "duplicate local '%s'", name);
                }
                if (dv->n == dv->cap) {
                    size_t ncap = dv->cap ? dv->cap * 2 : 8;
                    dv->v = (LocalDecl *)exec_xrealloc(dv->v, ncap * sizeof *dv->v);
                    dv->cap = ncap;
                }
                dv->v[dv->n].name = name;
                dv->v[dv->n].id = (int)dv->n;
                dv->v[dv->n].line = st->line;
                dv->v[dv->n].col = st->col;
                dv->v[dv->n].seen = false;
                dv->n++;
            }
            break;
        case LANG_STMT_IF:
            if (!collect_decls(ex, def, &st->u.if_stmt.then_body, dv) ||
                !collect_decls(ex, def, &st->u.if_stmt.else_body, dv)) {
                return false;
            }
            break;
        case LANG_STMT_WHILE:
            if (!collect_decls(ex, def, &st->u.while_stmt.body, dv)) {
                return false;
            }
            break;
        case LANG_STMT_REPEAT:
            if (!collect_decls(ex, def, &st->u.repeat_stmt.body, dv)) {
                return false;
            }
            break;
        case LANG_STMT_FOR:
            if (!collect_decls(ex, def, &st->u.for_stmt.body, dv)) {
                return false;
            }
            break;
        default:
            /* 嵌套 #macro 在执行时报错，此处不分析其内部 */
            break;
        }
    }
    return true;
}

static bool active_contains(const int *v, size_t n, int id) {
    for (size_t i = 0; i < n; i++) {
        if (v[i] == id) {
            return true;
        }
    }
    return false;
}

static bool check_occurrences(Exec *ex, const LangStmtList *list, LocalDecl *dv, size_t n_dv,
                              bool *seen, int **active, size_t *n_active, size_t *cap_active) {
    size_t base = *n_active;
    bool ok = true;

    for (size_t i = 0; i < list->n && ok; i++) {
        const LangStmt *st = list->v[i];
        switch (st->kind) {
        case LANG_STMT_LOCAL:
            for (size_t j = 0; j < st->u.local.n_names; j++) {
                LocalDecl *d = exec_decl_find(dv, n_dv, st->u.local.names[j]);
                if (!d) {
                    continue; /* collect_decls 已保证存在 */
                }
                seen[d->id] = true;
                if (*n_active == *cap_active) {
                    size_t ncap = *cap_active ? *cap_active * 2 : 8;
                    *active = (int *)exec_xrealloc(*active, ncap * sizeof **active);
                    *cap_active = ncap;
                }
                (*active)[(*n_active)++] = d->id;
            }
            break;
        case LANG_STMT_IF:
            ok = check_occurrences(ex, &st->u.if_stmt.then_body, dv, n_dv, seen, active, n_active,
                                   cap_active) &&
                 check_occurrences(ex, &st->u.if_stmt.else_body, dv, n_dv, seen, active, n_active,
                                   cap_active);
            break;
        case LANG_STMT_WHILE:
            ok = check_occurrences(ex, &st->u.while_stmt.body, dv, n_dv, seen, active, n_active,
                                   cap_active);
            break;
        case LANG_STMT_REPEAT:
            ok = check_occurrences(ex, &st->u.repeat_stmt.body, dv, n_dv, seen, active, n_active,
                                   cap_active);
            break;
        case LANG_STMT_FOR:
            ok = check_occurrences(ex, &st->u.for_stmt.body, dv, n_dv, seen, active, n_active,
                                   cap_active);
            break;
        case LANG_STMT_RAW:
            for (size_t j = 0; j < st->u.raw.n && ok; j++) {
                const LangTok *t = &st->u.raw.v[j];
                if (t->kind != LANG_TOK_IDENT) {
                    continue;
                }
                LocalDecl *d = exec_decl_find(dv, n_dv, t->text);
                if (!d) {
                    continue;
                }
                if (!seen[d->id]) {
                    ok = exec_fail(ex, t->line, t->col, "EX035",
                                   "local '%s' is used before its declaration", t->text);
                } else if (!active_contains(*active, *n_active, d->id)) {
                    ok = exec_fail(ex, t->line, t->col, "EX036", "local '%s' escapes its block",
                                   t->text);
                }
            }
            break;
        default:
            break;
        }
    }
    *n_active = base;
    return ok;
}

static void declvec_free(DeclVec *dv) {
    free(dv->v);
    dv->v = NULL;
    dv->n = 0;
    dv->cap = 0;
}

static bool validate_macro(Exec *ex, const LangStmt *def, MacroDef *out) {
    DeclVec dv = {NULL, 0, 0};
    bool ok;

    ok = collect_decls(ex, def, &def->u.macro_def.body, &dv);
    if (!ok) {
        declvec_free(&dv);
        return false;
    }

    bool *seen = NULL;
    if (dv.n > 0) {
        seen = (bool *)exec_xmalloc(dv.n * sizeof *seen);
        for (size_t i = 0; i < dv.n; i++) {
            seen[i] = false;
        }
    }
    int *active = NULL;
    size_t n_active = 0, cap_active = 0;
    ok = check_occurrences(ex, &def->u.macro_def.body, dv.v, dv.n, seen, &active, &n_active,
                           &cap_active);
    free(active);
    free(seen);

    if (!ok) {
        declvec_free(&dv);
        return false;
    }
    out->locals = dv.v;
    out->n_locals = dv.n;
    return true;
}

bool register_macro(Exec *ex, const LangStmt *def) {
    MacroDefNode *n = (MacroDefNode *)exec_xmalloc(sizeof *n);
    MacroDefNode **head = ex->cur_mod ? &ex->cur_mod->macros : &ex->macros;

    n->d.name = def->u.macro_def.name;
    n->d.def = def;
    n->d.locals = NULL;
    n->d.n_locals = 0;
    n->d.def_file = ex->file ? lang_pool_intern(ex->pool, ex->file, strlen(ex->file)) : NULL;
    n->d.owner = ex->cur_mod;
    n->d.home_scope = ex->cur_mod ? &ex->cur_mod->scope : &ex->global;
    if (!validate_macro(ex, def, &n->d)) {
        free(n);
        return false;
    }
    n->next = *head;
    *head = n;
    return true;
}

void register_expr(Exec *ex, const LangStmt *def) {
    ExprDefNode *n = (ExprDefNode *)exec_xmalloc(sizeof *n);
    ExprDefNode **head = ex->cur_mod ? &ex->cur_mod->exprs : &ex->exprs;

    n->d.name = def->u.expr_def.name;
    n->d.def = def;
    n->d.owner = ex->cur_mod;
    n->d.home_scope = ex->cur_mod ? &ex->cur_mod->scope : &ex->global;
    n->next = *head;
    *head = n;
}

/* ================================================================
 * 宏调用
 * ================================================================ */

bool macro_call_span_at(const LangTok *v, size_t n, size_t open, size_t *close) {
    int depth = 0;

    if (open >= n) {
        return false;
    }
    if (v[open].kind != LANG_TOK_PUNCT || strcmp(v[open].text, "(") != 0) {
        return false;
    }
    for (size_t i = open; i < n; i++) {
        if (v[i].kind != LANG_TOK_PUNCT) {
            continue;
        }
        if (strcmp(v[i].text, "(") == 0) {
            depth++;
        } else if (strcmp(v[i].text, ")") == 0) {
            depth--;
            if (depth == 0) {
                *close = i;
                return i == n - 1;
            }
            if (depth < 0) {
                return false;
            }
        }
    }
    return false;
}

bool macro_call_span(const LangTok *v, size_t n, size_t *close) {
    if (n < 3 || v[0].kind != LANG_TOK_IDENT) {
        return false;
    }
    return macro_call_span_at(v, n, 1, close);
}

/* 按顶层逗号切分 [v, v+n)。trailing 表示末尾存在多余逗号。 */
TokSlice *exec_split_args(const LangTok *v, size_t n, size_t *out_n, bool *trailing) {
    TokSlice *out = NULL;
    size_t n_out = 0, cap = 0;
    size_t start = 0;
    int depth = 0;

    *trailing = false;
    if (n == 0) {
        *out_n = 0;
        return NULL;
    }
    for (size_t i = 0; i <= n; i++) {
        bool at_end = i == n;
        bool at_comma = false;
        if (!at_end) {
            if (v[i].kind == LANG_TOK_PUNCT) {
                if (strcmp(v[i].text, "(") == 0 || strcmp(v[i].text, "[") == 0 ||
                    strcmp(v[i].text, "{") == 0) {
                    depth++;
                } else if (strcmp(v[i].text, ")") == 0 || strcmp(v[i].text, "]") == 0 ||
                           strcmp(v[i].text, "}") == 0) {
                    if (depth > 0) {
                        depth--;
                    }
                } else if (depth == 0 && strcmp(v[i].text, ",") == 0) {
                    at_comma = true;
                }
            }
        }
        if (at_end || at_comma) {
            if (n_out == cap) {
                cap = cap ? cap * 2 : 8;
                out = (TokSlice *)exec_xrealloc(out, cap * sizeof *out);
            }
            out[n_out].v = v + start;
            out[n_out].n = i - start;
            n_out++;
            start = i + 1;
            if (at_comma && i == n - 1) {
                *trailing = true;
            }
        }
    }
    *out_n = n_out;
    return out;
}

/* 收集宏调用的实参切片。
 *
 * 一般情况下按顶层逗号切分；但当最后一个形参是 stmt 时，它需要吃掉
 * 剩余全部记号（语句本身可以包含逗号，例如 emit(mov rax, 1)）。 */
static bool collect_macro_args(Exec *ex, const LangParam *params, size_t n_fixed, bool variadic,
                               const LangTok *toks, size_t open, size_t close, TokSlice **out_args,
                               size_t *out_n, int line, int col) {
    size_t region = close - open - 1;
    const LangTok *v = toks + open + 1;
    bool last_stmt = !variadic && n_fixed > 0 && params[n_fixed - 1].cls == LANG_PARAM_STMT;

    *out_args = NULL;
    *out_n = 0;

    if (last_stmt) {
        size_t k = n_fixed - 1;
        size_t boundary = 0;
        bool found = (k == 0 && region > 0);

        if (k > 0) {
            int depth = 0;
            size_t seen = 0;
            for (size_t i = 0; i < region; i++) {
                if (v[i].kind != LANG_TOK_PUNCT) {
                    continue;
                }
                if (strcmp(v[i].text, "(") == 0 || strcmp(v[i].text, "[") == 0 ||
                    strcmp(v[i].text, "{") == 0) {
                    depth++;
                } else if (strcmp(v[i].text, ")") == 0 || strcmp(v[i].text, "]") == 0 ||
                           strcmp(v[i].text, "}") == 0) {
                    if (depth > 0) {
                        depth--;
                    }
                } else if (depth == 0 && strcmp(v[i].text, ",") == 0) {
                    if (seen == k - 1) {
                        boundary = i;
                        found = true;
                        break;
                    }
                    seen++;
                }
            }
        }
        if (found) {
            TokSlice *prefix = NULL;
            size_t n_prefix = 0;
            if (k > 0) {
                bool trailing = false;
                prefix = exec_split_args(v, boundary, &n_prefix, &trailing);
                if (trailing || n_prefix != k) {
                    free(prefix);
                    return exec_fail(ex, line, col, "EX037", "malformed argument list");
                }
            }
            TokSlice *args = (TokSlice *)exec_xmalloc((k + 1) * sizeof *args);
            for (size_t i = 0; i < k; i++) {
                args[i] = prefix[i];
            }
            free(prefix);
            args[k].v = v + (k == 0 ? 0 : boundary + 1);
            args[k].n = region - (k == 0 ? 0 : boundary + 1);
            *out_args = args;
            *out_n = k + 1;
            return true;
        }
    }

    bool trailing = false;
    TokSlice *args = exec_split_args(v, region, out_n, &trailing);
    if (trailing) {
        free(args);
        return exec_fail(ex, line, col, "EX038", "expected argument after ','");
    }
    *out_args = args;
    return true;
}

static bool bind_macro_arg(Exec *ex, Scope *frame, Scope *caller, const LangParam *p,
                           const LangTok *v, size_t n, bool has_arg, int line, int col) {
    if (!has_arg) {
        if (p->n_defaults == 0) {
            return exec_fail(ex, line, col, "EX025", "missing argument for parameter '%s'",
                             p->name);
        }
        v = p->defaults;
        n = p->n_defaults;
    }

    switch (p->cls) {
    case LANG_PARAM_TOKENS: {
        LangTok *sub = NULL;
        size_t sn = 0;
        LVal val;

        if (!subst_tokens(ex, caller, v, n, &sub, &sn, NULL)) {
            return false;
        }
        memset(&val, 0, sizeof val);
        val.kind = LVAL_TOKENS;
        val.toks = sub;
        val.n_toks = sn;
        val.toks_owned = true;
        return define_value(ex, frame, p->name, true, val, line, col);
    }

    case LANG_PARAM_IDENT: {
        LangTok *sub = NULL;
        size_t sn = 0;
        LVal val;

        if (!subst_tokens(ex, caller, v, n, &sub, &sn, NULL)) {
            return false;
        }
        if (sn != 1 || sub[0].kind != LANG_TOK_IDENT) {
            lang_toklist_free(sub, sn);
            return exec_fail(ex, line, col, "EX026", "parameter '%s' expects an identifier",
                             p->name);
        }
        memset(&val, 0, sizeof val);
        val.kind = LVAL_NAME;
        val.text = sub[0].text;
        val.env = caller;
        lang_toklist_free(sub, sn);
        return define_value(ex, frame, p->name, true, val, line, col);
    }

    case LANG_PARAM_VALUE: {
        LangTok *sub = NULL;
        size_t sn = 0;
        LangExpr *e = NULL;
        LVal val;

        if (!subst_tokens(ex, caller, v, n, &sub, &sn, NULL)) {
            return false;
        }
        if (!lang_parse_expr_tokens_tatum(ex->file, sub, sn, &e)) {
            lang_toklist_free(sub, sn);
            return false;
        }
        bool ok = eval_expr(ex, e, caller, &val);
        lang_expr_free(e);
        lang_toklist_free(sub, sn);
        if (!ok) {
            return false;
        }
        return define_value(ex, frame, p->name, true, val, line, col);
    }

    case LANG_PARAM_STMT: {
        /* 允许把外层 stmt 参数原样转发，避免无意义的重新解析 */
        if (has_arg && n == 1 && v[0].kind == LANG_TOK_IDENT) {
            const Binding *b = scope_lookup(caller, v[0].text);
            if (b && b->val.kind == LVAL_STMT) {
                LVal val;
                memset(&val, 0, sizeof val);
                val.kind = LVAL_STMT;
                val.stmt = b->val.stmt;
                val.stmt_owned = false;
                return define_value(ex, frame, p->name, true, val, line, col);
            }
        }
        LangTok *sub = NULL;
        size_t sn = 0;
        LangStmt *st = NULL;
        LVal val;

        if (!subst_tokens(ex, caller, v, n, &sub, &sn, NULL)) {
            return false;
        }
        if (!lang_parse_stmt_tokens(ex->file, sub, sn, &st)) {
            lang_toklist_free(sub, sn);
            return false;
        }
        lang_toklist_free(sub, sn);
        memset(&val, 0, sizeof val);
        val.kind = LVAL_STMT;
        val.stmt = st;
        val.stmt_owned = true;
        return define_value(ex, frame, p->name, true, val, line, col);
    }

    case LANG_PARAM_REG:
    case LANG_PARAM_MEM:
    case LANG_PARAM_IMM: {
        /* ADR-0243 D1: substitute in the caller scope, then validate the
         * accepted raw token slice with the shared classifier. */
        LangOperandClass want = p->cls == LANG_PARAM_REG   ? LANG_OPERAND_REG
                                : p->cls == LANG_PARAM_MEM ? LANG_OPERAND_MEM
                                                           : LANG_OPERAND_IMM;
        LangTok *sub = NULL;
        size_t sn = 0;
        LVal val;

        if (!subst_tokens(ex, caller, v, n, &sub, &sn, NULL)) {
            return false;
        }
        if (lang_operand_classify(sub, sn) != want) {
            lang_toklist_free(sub, sn);
            if (p->cls == LANG_PARAM_REG) {
                return exec_fail(ex, line, col, "EX064", "parameter '%s' expects a register",
                                 p->name);
            }
            if (p->cls == LANG_PARAM_MEM) {
                return exec_fail(ex, line, col, "EX065", "parameter '%s' expects a memory operand",
                                 p->name);
            }
            return exec_fail(ex, line, col, "EX066", "parameter '%s' expects an immediate operand",
                             p->name);
        }
        memset(&val, 0, sizeof val);
        val.kind = LVAL_TOKENS;
        val.toks = sub;
        val.n_toks = sn;
        val.toks_owned = true;
        return define_value(ex, frame, p->name, true, val, line, col);
    }
    }

    return exec_fail(ex, line, col, "EX022", "unsupported parameter class");
}

static bool bind_variadic(Exec *ex, Scope *frame, Scope *caller, const LangParam *p,
                          const TokSlice *args, size_t n_args, size_t first, int line, int col) {
    TokBuf b;
    LVal val;

    memset(&b, 0, sizeof b);
    b.pool = ex->pool;
    for (size_t i = first; i < n_args; i++) {
        if (i > first) {
            tb_push(&b, LANG_TOK_PUNCT, ",", line, col);
        }
        LangTok *sub = NULL;
        size_t sn = 0;
        if (!subst_tokens(ex, caller, args[i].v, args[i].n, &sub, &sn, NULL)) {
            tb_free(&b);
            return false;
        }
        for (size_t j = 0; j < sn; j++) {
            tb_push_clone(&b, &sub[j], sub[j].line, sub[j].col);
        }
        lang_toklist_free(sub, sn);
    }
    memset(&val, 0, sizeof val);
    val.kind = LVAL_TOKENS;
    val.toks = b.v;
    val.n_toks = b.n;
    val.toks_owned = true;
    return define_value(ex, frame, p->name, true, val, line, col);
}

static bool macro_arity(Exec *ex, const MacroDef *m, const LangParam *params, size_t n_params,
                        size_t n_args, int line, int col, size_t *n_fixed) {
    size_t n_required = 0;
    bool variadic = false;

    *n_fixed = n_params;
    for (size_t i = 0; i < n_params; i++) {
        if (params[i].variadic) {
            variadic = true;
            *n_fixed = i;
        } else if (params[i].n_defaults == 0) {
            n_required++;
        }
    }
    if (variadic) {
        if (n_args < n_required) {
            return exec_fail(ex, line, col, "EX039",
                             "macro '%s' expects at least %zu argument(s), "
                             "got %zu",
                             m->name, n_required, n_args);
        }
    } else if (n_args < n_required || n_args > *n_fixed) {
        return exec_fail(ex, line, col, "EX039", "macro '%s' expects %zu..%zu argument(s), got %zu",
                         m->name, n_required, *n_fixed, n_args);
    }
    return true;
}

bool call_macro(Exec *ex, const MacroDef *m, Scope *caller, const LangTok *toks, size_t open,
                size_t close, int line, int col) {
    const LangStmt *def = m->def;
    const LangParam *params = def->u.macro_def.params;
    size_t n_params = def->u.macro_def.n_params;
    size_t n_fixed = 0;
    size_t n_args = 0;
    TokSlice *args = NULL;
    /* 变参存在时，最后一个形参不参与 stmt 的“吃掉剩余记号”规则 */
    bool has_variadic = n_params > 0 && params[n_params - 1].variadic;

    if (!collect_macro_args(ex, params, has_variadic ? n_params - 1 : n_params, has_variadic, toks,
                            open, close, &args, &n_args, line, col)) {
        return false;
    }
    if (!macro_arity(ex, m, params, n_params, n_args, line, col, &n_fixed)) {
        free(args);
        return false;
    }
    if (!push_frame(ex, m->name, false, line, col)) {
        free(args);
        return false;
    }

    /* ADR-0242 D1: record one expansion-chain node per invocation after the
     * frame was pushed; every exit restores exp_cur before pop_frame. */
    int saved_exp = ex->exp_cur;
    LangExpNode node;
    node.name = m->name ? lang_pool_intern(ex->pool, m->name, strlen(m->name)) : NULL;
    node.call_file = ex->file ? lang_pool_intern(ex->pool, ex->file, strlen(ex->file)) : NULL;
    node.call_line = line;
    node.call_col = col;
    const char *def_file = m->def_file ? m->def_file : ex->file;
    node.def_file = def_file ? lang_pool_intern(ex->pool, def_file, strlen(def_file)) : NULL;
    node.def_line = def->line;
    node.def_col = def->col;
    node.parent = saved_exp;
    int exp_id = lang_exp_push(ex->ir, &node);
    if (exp_id > 0) {
        ex->exp_cur = exp_id;
    }

    Scope frame;
    scope_init(&frame, m->home_scope ? m->home_scope : &ex->global);
    bool ok = true;
    for (size_t i = 0; i < n_fixed && ok; i++) {
        ok = bind_macro_arg(ex, &frame, caller, &params[i], i < n_args ? args[i].v : NULL,
                            i < n_args ? args[i].n : 0, i < n_args, line, col);
    }
    if (ok && n_params > n_fixed) {
        ok = bind_variadic(ex, &frame, caller, &params[n_fixed], args, n_args, n_fixed, line, col);
    }
    free(args);
    if (!ok) {
        ex->exp_cur = saved_exp;
        scope_free(&frame);
        pop_frame(ex);
        return false;
    }

    MacroCtx ctx;
    ctx.def = m;
    ctx.prev = ex->mctx;
    ctx.fresh = NULL;
    ctx.serial = ex->serial;
    if (m->n_locals > 0) {
        ctx.fresh = (const char **)exec_xmalloc(m->n_locals * sizeof *ctx.fresh);
        for (size_t i = 0; i < m->n_locals; i++) {
            SBuf b;
            sbuf_init(&b);
            sbuf_printf(&b, "..@%lu.%s", ex->serial, m->locals[i].name);
            /* 新鲜名唯一，但仍从池里取：省掉逐串 malloc 头与随后的 free */
            ctx.fresh[i] = lang_pool_intern(ex->pool, b.data ? b.data : "", b.len);
            sbuf_free(&b);
        }
    }
    ex->serial++;
    ex->mctx = &ctx;

    int saved_loop = ex->loop_depth;
    ImportMod *saved_mod = ex->cur_mod;
    Ctrl ctrl = CTRL_NORMAL;
    ex->loop_depth = 0;
    ex->cur_mod = m->owner;
    /* ADR-0242 D1: statements emitted by the body carry the definition file. */
    const char *saved_file = ex->file;
    if (m->def_file) {
        ex->file = m->def_file;
    }
    ok = exec_block(ex, &def->u.macro_def.body, &frame, &ctrl);
    ex->file = saved_file;
    ex->cur_mod = saved_mod;
    ex->loop_depth = saved_loop;
    ex->mctx = ctx.prev;
    ex->exp_cur = saved_exp;

    free(ctx.fresh); /* 名字借用池 */
    scope_free(&frame);
    pop_frame(ex);
    (void)ctrl; /* #return 到此为止；#break/#continue 无法越出宏体 */
    return ok;
}
