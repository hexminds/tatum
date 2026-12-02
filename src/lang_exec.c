#include "lang_exec_internal.h"

/* lang_exec.c: 入口、语句控制（#local/#while/#repeat/#for）、源标记与清理。 */


/* ================================================================
 * 前向声明
 * ================================================================ */

static bool exec_list(Exec *ex, const LangStmtList *list, Scope *scope,
                      Ctrl *ctrl);

static bool exec_stmt(Exec *ex, const LangStmt *s, Scope *scope, Ctrl *ctrl);


/* ================================================================
 * 诊断与内存
 * ================================================================ */

/* 执行期错误出口：所有调用点都必须给出码（TC-075）。 */
bool exec_fail(Exec *ex, int line, int col, const char *code,
                      const char *fmt, ...) {
    char    buf[512];
    va_list ap;

    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    diag_error_c_at(code, ex->file, line, col, "%s", buf);
    return false;
}


/* ================================================================
 * 语句执行
 * ================================================================ */

static bool exec_local(Exec *ex, const LangStmt *s, Scope *scope) {
    if (!ex->mctx) {
        return exec_fail(ex, s->line, s->col, "EX040",
                         "#local is only allowed inside #macro");
    }
    for (size_t i = 0; i < s->u.local.n_names; i++) {
        const char    *name = s->u.local.names[i];
        const LocalDecl *d = find_local(ex->mctx->def, name);
        if (!d) {
            return exec_fail(ex, s->line, s->col, "EX041",
                             "unknown local '%s'", name);
        }
        LVal val;
        memset(&val, 0, sizeof val);
        val.kind = LVAL_LOCAL;
        val.text = ex->mctx->fresh[d->id];
        if (!define_value(ex, scope, name, true, val, s->line, s->col)) {
            return false;
        }
    }
    return true;
}


/* ---------------- 源位置标记（ADR-0063 D4） ----------------
 * preproc 的 --line-markers 产物是 `%line <行> "<文件>" ["<宏名>"]`。
 * lang 侧把它当**位置指令**消费：不产生语句、不进 IR、不进清单统计
 * （否则 `stmts` 会多算一条）。手写同样接受——`%` 不是合法标识符字符，
 * 与既有语句不冲突。 */

static bool is_src_marker(const LangStmt *s) {
    return lang_srcmark_looks_like(s->u.raw.v, s->u.raw.n);
}


/* 标记只**校验**、不建表：表由 `lang_run` 在 parse 之前一次建好
 * （ADR-0095 D2）——否则 parse 阶段的 `PA…` 诊断查不到表。解析口径与
 * 建表阶段共用 `lang_srcmark_parse()`，文案也只写在那一边。 */
static bool exec_src_marker(Exec *ex, const LangStmt *s) {
    const LangTok *v = s->u.raw.v;
    size_t         bad_idx = 0;
    LangSrcMark    mk;
    SBuf           err;

    sbuf_init(&err);
    LangSrcMarkStatus st = lang_srcmark_parse(v, s->u.raw.n, ex->pool, &mk,
                                              &bad_idx, &err);
    if (st != LANG_SRCMARK_BAD) {
        sbuf_free(&err);
        if (st == LANG_SRCMARK_OK && ex->own_srcmap) {
            mk.pp_line = s->line;
            lang_srcmap_push(&ex->ir->srcmap, mk.pp_line, mk.src_line, mk.file,
                             mk.chain, mk.in_macro, mk.defs.v, mk.defs.n,
                             mk.ats.v, mk.ats.n);
            /* push 里已经 memcpy 过，parse 出来的两组数组归这里释放。 */
            free(mk.defs.v);
            free(mk.ats.v);
        } else if (st == LANG_SRCMARK_OK) {
            free(mk.defs.v);
            free(mk.ats.v);
        }
        return true;
    }
    const LangTok *t = bad_idx < s->u.raw.n ? &v[bad_idx] : &v[0];
    bool ok = exec_fail(ex, t->line, t->col, "AS240", "%s",
                        err.data ? err.data : "malformed source marker");
    sbuf_free(&err);
    return ok;
}

static bool exec_raw(Exec *ex, const LangStmt *s, Scope *scope, Ctrl *ctrl) {
    const LangTok *v = s->u.raw.v;
    size_t         n = s->u.raw.n;
    size_t         close = 0;

    if (is_src_marker(s)) {
        return exec_src_marker(ex, s);
    }

    /* stmt 参数作为整条语句替换 */
    if (n == 1 && v[0].kind == LANG_TOK_IDENT) {
        const Binding *b = scope_lookup(scope, v[0].text);
        if (b && b->val.kind == LVAL_STMT) {
            return exec_stmt(ex, b->val.stmt, scope, ctrl);
        }
    }

    /* 宏调用：NAME(...)，且右括号位于语句末尾；被同名绑定遮蔽时不展开 */
    if (macro_call_span(v, n, &close) &&
        scope_lookup(scope, v[0].text) == NULL) {
        const MacroDef *m = find_macro(ex, v[0].text);
        if (m) {
            return call_macro(ex, m, scope, v, 1, close, s->line, s->col);
        }
    }

    LangTok *out = NULL;
    size_t   on = 0;
    bool     changed = false;
    if (!subst_tokens(ex, scope, v, n, &out, &on, &changed)) {
        return false;
    }
    if (!changed && on == n && !s->u.raw.owned) {
        /* 一个标识符都没被替换：结果与输入逐记号相同，直接别名 AST 切片，
         * 不再为这条语句持有一份副本（ADR-0038 D3）。
         *
         * 只对**模块解析出的**语句成立：语句实参（宏的 `stmt` 参数）的数组
         * 归 LangStmt 自己，宏帧结束就释放，IR 不能借用。 */
        free(out);
        lang_ir_push_slice(ex->ir, v, n, s->line, s->col);
        return true;
    }
    lang_ir_push(ex->ir, out, on, s->line, s->col);
    return true;
}

static bool exec_while(Exec *ex, const LangStmt *s, Scope *scope,
                       Ctrl *ctrl) {
    size_t count = 0;

    ex->loop_depth++;
    for (;;) {
        int64_t cond;
        if (!eval_expr(ex, s->u.while_stmt.cond, scope, &cond)) {
            ex->loop_depth--;
            return false;
        }
        if (!cond) {
            break;
        }
        if (count >= (size_t)ex->max_rep) {
            ex->loop_depth--;
            return exec_fail(ex, s->line, s->col, "EX042",
                             "loop iteration count exceeds limit %d",
                             ex->max_rep);
        }
        count++;
        Ctrl c;
        if (!exec_block(ex, &s->u.while_stmt.body, scope, &c)) {
            ex->loop_depth--;
            return false;
        }
        if (c == CTRL_BREAK) {
            break;
        }
        if (c == CTRL_RETURN) {
            *ctrl = CTRL_RETURN;
            break;
        }
    }
    ex->loop_depth--;
    return true;
}

static bool exec_repeat(Exec *ex, const LangStmt *s, Scope *scope,
                        Ctrl *ctrl) {
    int64_t n;

    if (!eval_expr(ex, s->u.repeat_stmt.count, scope, &n)) {
        return false;
    }
    if (n < 0) {
        return exec_fail(ex, s->line, s->col, "EX043",
                         "repeat count must be non-negative (got %lld)",
                         (long long)n);
    }
    if (n > (int64_t)ex->max_rep) {
        return exec_fail(ex, s->line, s->col, "EX042",
                         "repeat count %lld exceeds limit %d", (long long)n,
                         ex->max_rep);
    }

    ex->loop_depth++;
    for (int64_t i = 0; i < n; i++) {
        Ctrl c;
        if (!exec_block(ex, &s->u.repeat_stmt.body, scope, &c)) {
            ex->loop_depth--;
            return false;
        }
        if (c == CTRL_BREAK) {
            break;
        }
        if (c == CTRL_RETURN) {
            *ctrl = CTRL_RETURN;
            break;
        }
    }
    ex->loop_depth--;
    return true;
}

static bool exec_for_iter(Exec *ex, const LangStmt *s, Scope *scope, LVal val,
                          Ctrl *ctrl) {
    Scope iter;
    scope_init(&iter, scope);
    bool ok = define_value(ex, &iter, s->u.for_stmt.var, true, val, s->line,
                           s->col);
    if (ok) {
        ok = exec_block(ex, &s->u.for_stmt.body, &iter, ctrl);
    }
    scope_free(&iter);
    return ok;
}

static bool exec_for(Exec *ex, const LangStmt *s, Scope *scope, Ctrl *ctrl) {
    const LangSeq *seq = &s->u.for_stmt.seq;
    size_t         count = 0;

    ex->loop_depth++;
    if (seq->kind == LANG_SEQ_LIST) {
        for (size_t i = 0; i < seq->n_elems; i++) {
            if (count >= (size_t)ex->max_rep) {
                ex->loop_depth--;
                return exec_fail(ex, s->line, s->col, "EX042",
                                 "loop iteration count exceeds limit %d",
                                 ex->max_rep);
            }
            count++;
            LVal val;
            memset(&val, 0, sizeof val);
            val.kind = LVAL_TOKENS;
            val.toks = seq->elems[i].v;
            val.n_toks = seq->elems[i].n;
            Ctrl c;
            if (!exec_for_iter(ex, s, scope, val, &c)) {
                ex->loop_depth--;
                return false;
            }
            if (c == CTRL_BREAK) {
                break;
            }
            if (c == CTRL_RETURN) {
                *ctrl = CTRL_RETURN;
                break;
            }
        }
    } else if (seq->kind == LANG_SEQ_RANGE) {
        int64_t start, stop, step = 1;
        if (!eval_expr(ex, seq->start, scope, &start) ||
            !eval_expr(ex, seq->stop, scope, &stop)) {
            ex->loop_depth--;
            return false;
        }
        if (seq->step && !eval_expr(ex, seq->step, scope, &step)) {
            ex->loop_depth--;
            return false;
        }
        if (step == 0) {
            ex->loop_depth--;
            return exec_fail(ex, s->line, s->col, "EX044",
                             "for step must not be zero");
        }
        int64_t v = start;
        for (;;) {
            if (step > 0 ? v >= stop : v <= stop) {
                break;
            }
            if (count >= (size_t)ex->max_rep) {
                ex->loop_depth--;
                return exec_fail(ex, s->line, s->col, "EX042",
                                 "loop iteration count exceeds limit %d",
                                 ex->max_rep);
            }
            count++;
            LVal val;
            memset(&val, 0, sizeof val);
            val.kind = LVAL_INT;
            val.i = v;
            Ctrl c;
            if (!exec_for_iter(ex, s, scope, val, &c)) {
                ex->loop_depth--;
                return false;
            }
            if (c == CTRL_BREAK) {
                break;
            }
            if (c == CTRL_RETURN) {
                *ctrl = CTRL_RETURN;
                break;
            }
            if (step > 0) {
                if (v > INT64_MAX - step) {
                    break;
                }
            } else if (v < INT64_MIN - step) {
                break;
            }
            v += step;
        }
    } else { /* LANG_SEQ_SOURCE */
        const LangExpr *src = seq->source;
        if (!src || src->kind != LANG_EXPR_IDENT) {
            ex->loop_depth--;
            return exec_fail(ex, s->line, s->col, "EX045",
                             "for sequence must be a token list or a range");
        }
        const Binding *b = scope_lookup(scope, src->u.text);
        if (!b || b->val.kind != LVAL_TOKENS) {
            ex->loop_depth--;
            return exec_fail(ex, s->line, s->col, "EX045",
                             "for sequence '%s' is not a token list",
                             src->u.text);
        }
        bool     trailing = false;
        size_t   n_elems = 0;
        TokSlice *elems = exec_split_args(b->val.toks, b->val.n_toks, &n_elems,
                                     &trailing);
        (void)trailing;
        for (size_t i = 0; i < n_elems; i++) {
            if (count >= (size_t)ex->max_rep) {
                free(elems);
                ex->loop_depth--;
                return exec_fail(ex, s->line, s->col, "EX042",
                                 "loop iteration count exceeds limit %d",
                                 ex->max_rep);
            }
            count++;
            LVal val;
            memset(&val, 0, sizeof val);
            val.kind = LVAL_TOKENS;
            val.toks = elems[i].v;
            val.n_toks = elems[i].n;
            Ctrl c;
            if (!exec_for_iter(ex, s, scope, val, &c)) {
                free(elems);
                ex->loop_depth--;
                return false;
            }
            if (c == CTRL_BREAK) {
                break;
            }
            if (c == CTRL_RETURN) {
                *ctrl = CTRL_RETURN;
                break;
            }
        }
        free(elems);
    }
    ex->loop_depth--;
    return true;
}

static bool exec_stmt(Exec *ex, const LangStmt *s, Scope *scope, Ctrl *ctrl) {
    *ctrl = CTRL_NORMAL;

    switch (s->kind) {
    case LANG_STMT_CONST:
    case LANG_STMT_VAR: {
        int64_t v;
        LVal    val;

        if (!eval_expr(ex, s->u.binding.value, scope, &v)) {
            return false;
        }
        memset(&val, 0, sizeof val);
        val.kind = LVAL_INT;
        val.i = v;
        if (!scope_define(scope, s->u.binding.name,
                          s->kind == LANG_STMT_CONST, val)) {
            return exec_fail(ex, s->line, s->col, "EX016", "redefinition of '%s'",
                             s->u.binding.name);
        }
        return true;
    }

    case LANG_STMT_ASSIGN: {
        Binding *b = scope_find(scope, s->u.binding.name);
        if (!b) {
            return exec_fail(ex, s->line, s->col, "EX046",
                             "assignment to undefined name '%s'",
                             s->u.binding.name);
        }
        if (b->is_const) {
            return exec_fail(ex, s->line, s->col, "EX047", "cannot assign to '%s'",
                             s->u.binding.name);
        }
        if (b->val.kind != LVAL_INT) {
            return exec_fail(ex, s->line, s->col, "EX047", "cannot assign to '%s'",
                             s->u.binding.name);
        }
        int64_t v;
        if (!eval_expr(ex, s->u.binding.value, scope, &v)) {
            return false;
        }
        b->val.i = v;
        return true;
    }

    case LANG_STMT_EXPR_DEF:
        register_expr(ex, s);
        return true;

    case LANG_STMT_MACRO_DEF:
        if (ex->mctx) {
            return exec_fail(ex, s->line, s->col, "EX048",
                             "nested #macro definition is not allowed");
        }
        return register_macro(ex, s);

    case LANG_STMT_LOCAL:
        return exec_local(ex, s, scope);

    case LANG_STMT_IF: {
        int64_t cond;
        if (!eval_expr(ex, s->u.if_stmt.cond, scope, &cond)) {
            return false;
        }
        if (cond) {
            return exec_block(ex, &s->u.if_stmt.then_body, scope, ctrl);
        }
        return exec_block(ex, &s->u.if_stmt.else_body, scope, ctrl);
    }

    case LANG_STMT_WHILE:
        return exec_while(ex, s, scope, ctrl);

    case LANG_STMT_REPEAT:
        return exec_repeat(ex, s, scope, ctrl);

    case LANG_STMT_FOR:
        return exec_for(ex, s, scope, ctrl);

    case LANG_STMT_BREAK:
        if (ex->loop_depth == 0) {
            return exec_fail(ex, s->line, s->col, "EX049", "#break outside loop");
        }
        *ctrl = CTRL_BREAK;
        return true;

    case LANG_STMT_CONTINUE:
        if (ex->loop_depth == 0) {
            return exec_fail(ex, s->line, s->col, "EX050",
                             "#continue outside loop");
        }
        *ctrl = CTRL_CONTINUE;
        return true;

    case LANG_STMT_RETURN:
        if (!ex->mctx) {
            return exec_fail(ex, s->line, s->col, "EX051",
                             "#return outside #macro");
        }
        *ctrl = CTRL_RETURN;
        return true;

    case LANG_STMT_RAW:
        return exec_raw(ex, s, scope, ctrl);
    }

    return exec_fail(ex, s->line, s->col, "EX022", "unsupported statement");
}

static bool exec_list(Exec *ex, const LangStmtList *list, Scope *scope,
                      Ctrl *ctrl) {
    *ctrl = CTRL_NORMAL;
    for (size_t i = 0; i < list->n; i++) {
        Ctrl c;
        if (!exec_stmt(ex, list->v[i], scope, &c)) {
            /* 恢复（ADR-0039 D4）：跳过这条语句继续。可行前提是失败路径
             * 都已 scope_free/pop_frame 解退（call_macro 逐路径检查）。 */
            if (diag_over_limit()) {
                return false;
            }
            continue;
        }
        if (c != CTRL_NORMAL) {
            *ctrl = c;
            return true;
        }
    }
    return true;
}

bool exec_block(Exec *ex, const LangStmtList *list, Scope *parent,
                       Ctrl *ctrl) {
    Scope scope;
    scope_init(&scope, parent);
    bool ok = exec_list(ex, list, &scope, ctrl);
    scope_free(&scope);
    return ok;
}


/* ================================================================
 * 入口与清理
 * ================================================================ */

static void free_defs(Exec *ex) {
    MacroDefNode *m = ex->macros;
    while (m) {
        MacroDefNode *next = m->next;
        free(m->d.locals); /* 名字全部借用池 */
        free(m);
        m = next;
    }
    ex->macros = NULL;

    ExprDefNode *e = ex->exprs;
    while (e) {
        ExprDefNode *next = e->next;
        free(e); /* 名字借用池 */
        e = next;
    }
    ex->exprs = NULL;
}

bool lang_exec(const char *file, const LangModule *mod,
               const TatumOptions *opt, LangPool *pool, LangIr *out) {
    Exec ex;
    LangStmtList top;

    memset(&ex, 0, sizeof ex);
    ex.file = file ? file : "<input>";
    ex.opt = opt;
    ex.pool = pool;
    ex.ir = out;
    ex.own_srcmap = out->srcmap.n == 0;
    ex.max_depth = (opt && opt->max_depth > 0) ? opt->max_depth
                                               : TATUM_DEFAULT_MAX_DEPTH;
    ex.max_rep = (opt && opt->max_rep > 0) ? opt->max_rep
                                           : TATUM_DEFAULT_MAX_REP;
    ex.serial = 1;
    scope_init(&ex.global, NULL);

    top.v = mod->v;
    top.n = mod->n;

    diag_set_trace(exec_trace, &ex);
    Ctrl ctrl = CTRL_NORMAL;
    int  before = diag_error_count();
    bool ok = exec_list(&ex, &top, &ex.global, &ctrl);
    diag_set_trace(NULL, NULL);

    scope_free(&ex.global);
    free_defs(&ex);
    free(ex.stack);
    /* 恢复后 IR 缺语句、结构不再可信，有错即失败，不交给汇编（D1）。 */
    return ok && diag_error_count() == before;
}
