/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "lang_exec_internal.h"

/* lang_exec.c: 入口、语句控制（#local/#while/#repeat/#for）、源标记与清理。 */

/* ================================================================
 * 前向声明
 * ================================================================ */

static bool exec_list(Exec *ex, const LangStmtList *list, Scope *scope, Ctrl *ctrl);

static bool exec_stmt(Exec *ex, const LangStmt *s, Scope *scope, Ctrl *ctrl);

/* ================================================================
 * 诊断与内存
 * ================================================================ */

/* 执行期错误出口：所有调用点都必须给出码（TC-075）。 */
bool exec_fail(Exec *ex, int line, int col, const char *code, const char *fmt, ...) {
    char buf[512];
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
        return exec_fail(ex, s->line, s->col, "EX040", "#local is only allowed inside #macro");
    }
    for (size_t i = 0; i < s->u.local.n_names; i++) {
        const char *name = s->u.local.names[i];
        const LocalDecl *d = find_local(ex->mctx->def, name);
        if (!d) {
            return exec_fail(ex, s->line, s->col, "EX041", "unknown local '%s'", name);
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
    size_t bad_idx = 0;
    LangSrcMark mk;
    SBuf err;

    sbuf_init(&err);
    LangSrcMarkStatus st = lang_srcmark_parse(v, s->u.raw.n, ex->pool, &mk, &bad_idx, &err);
    if (st != LANG_SRCMARK_BAD) {
        sbuf_free(&err);
        if (st == LANG_SRCMARK_OK && ex->own_srcmap) {
            mk.pp_line = s->line;
            lang_srcmap_push(&ex->ir->srcmap, mk.pp_line, mk.src_line, mk.file, mk.chain,
                             mk.in_macro, mk.defs.v, mk.defs.n, mk.ats.v, mk.ats.n);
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

static bool raw_is_declarative(const LangTok *v, size_t n) {
    if (n == 0) {
        return true;
    }
    if (v[0].kind != LANG_TOK_IDENT) {
        return false;
    }
    if (strcasecmp(v[0].text, "extern") == 0 || strcasecmp(v[0].text, "type") == 0) {
        return true;
    }
    return n >= 2 && v[1].kind == LANG_TOK_IDENT && strcasecmp(v[1].text, "equ") == 0;
}

static bool exec_raw(Exec *ex, const LangStmt *s, Scope *scope, Ctrl *ctrl) {
    const LangTok *v = s->u.raw.v;
    size_t n = s->u.raw.n;
    size_t close = 0;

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

    /* Qualified macro call: alias::macro(...) (ADR-0241 D3.3). */
    if (n >= 5 && v[0].kind == LANG_TOK_IDENT && v[1].kind == LANG_TOK_SCOPE &&
        v[2].kind == LANG_TOK_IDENT && v[3].kind == LANG_TOK_PUNCT && strcmp(v[3].text, "(") == 0) {
        size_t qclose = 0;
        if (macro_call_span_at(v, n, 3, &qclose)) {
            ImportMod *m = scope_lookup_alias(scope, v[0].text);
            if (!m) {
                return exec_fail(ex, s->line, s->col, "EX063", "unknown namespace alias '%s'",
                                 v[0].text);
            }
            const MacroDef *qm = module_find_macro(m, v[2].text);
            if (!qm) {
                return exec_fail(ex, s->line, s->col, "EX063", "unknown exported macro '%s::%s'",
                                 v[0].text, v[2].text);
            }
            return call_macro(ex, qm, scope, v, 3, qclose, s->line, s->col);
        }
    }

    /* 宏调用：NAME(...)，且右括号位于语句末尾；被同名绑定遮蔽时不展开 */
    if (macro_call_span(v, n, &close) && scope_lookup(scope, v[0].text) == NULL) {
        const MacroDef *m = find_macro(ex, v[0].text);
        if (m) {
            return call_macro(ex, m, scope, v, 1, close, s->line, s->col);
        }
    }

    LangTok *out = NULL;
    size_t on = 0;
    bool changed = false;
    if (!subst_tokens(ex, scope, v, n, &out, &on, &changed)) {
        return false;
    }
    if (ex->loading_import && !raw_is_declarative(out, on)) {
        lang_toklist_free(out, on);
        return exec_fail(ex, s->line, s->col, "EX061",
                         "only extern/type/equ declarations are allowed in an imported file");
    }
    if (!changed && on == n && !s->u.raw.owned && ex->n_children == 0 && ex->n_imports == 0) {
        /* 一个标识符都没被替换：结果与输入逐记号相同，直接别名 AST 切片，
         * 不再为这条语句持有一份副本（ADR-0038 D3）。
         *
         * 只对**模块解析出的**语句成立：语句实参（宏的 `stmt` 参数）的数组
         * 归 LangStmt 自己，宏帧结束就释放，IR 不能借用；加载过 #include 子
         * 模块时子模块在 lang_exec 结束即释放，同样必须深拷贝记号数组。 */
        free(out);
        lang_ir_push_slice_at(ex->ir, ex->file, v, n, s->line, s->col);
        if (on > 0 && ex->exp_cur > 0) {
            lang_ir_set_exp(ex->ir, ex->exp_cur);
        }
        return true;
    }
    lang_ir_push_at(ex->ir, ex->file, out, on, s->line, s->col);
    if (on > 0 && ex->exp_cur > 0) {
        lang_ir_set_exp(ex->ir, ex->exp_cur);
    }
    return true;
}

/* #assert (cond, "message") (ADR-0250 D3): 只做绑定替换，不展开宏；条件以
 * 记号切片下沉 IR，由汇编器在第二趟结束、最终布局稳定后求值。允许出现在
 * #import 声明文件里（零字节、只读性质，与 extern/type/equ 声明一致）。 */
static bool exec_assert(Exec *ex, const LangStmt *s, Scope *scope) {
    LangTok *out = NULL;
    size_t on = 0;

    if (!subst_tokens(ex, scope, s->u.assert_stmt.cond, s->u.assert_stmt.n_cond, &out, &on, NULL)) {
        return false;
    }
    lang_ir_push_assert_at(ex->ir, ex->file, out, on, s->u.assert_stmt.msg, s->line, s->col);
    if (on > 0 && ex->exp_cur > 0) {
        lang_ir_set_exp(ex->ir, ex->exp_cur);
    }
    return true;
}

/* ================================================================
 * #include (ADR-0241 D1)
 * ================================================================ */

static bool path_is_abs(const char *p) {
    if (!p || !p[0]) {
        return false;
    }
    if (p[0] == '/' || p[0] == '\\') {
        return true;
    }
    if (((p[0] >= 'A' && p[0] <= 'Z') || (p[0] >= 'a' && p[0] <= 'z')) && p[1] == ':' &&
        (p[2] == '/' || p[2] == '\\')) {
        return true;
    }
    return false;
}

static bool probe_file(const char *path) {
    FILE *fp = fopen_utf8(path, "rb");
    if (!fp) {
        return false;
    }
    fclose(fp);
    return true;
}

static void sbuf_reset_buf(SBuf *b) {
    b->len = 0;
    if (b->data) {
        b->data[0] = '\0';
    }
}

static void join_dir_file(const char *dir, size_t dir_len, const char *rel, SBuf *out) {
    sbuf_reset_buf(out);
    if (dir_len > 0) {
        sbuf_putn(out, dir, dir_len);
        char last = dir[dir_len - 1];
        if (last != '/' && last != '\\') {
            sbuf_putc(out, '/');
        }
    }
    sbuf_puts(out, rel);
}

/* Resolve #include path: absolute -> dir_of(cur_file) -> -I dirs (ADR-0241 D1). */
static bool resolve_include_path(const Exec *ex, const char *rel, SBuf *resolved) {
    sbuf_reset_buf(resolved);
    if (path_is_abs(rel)) {
        if (probe_file(rel)) {
            sbuf_puts(resolved, rel);
            return true;
        }
        return false;
    }
    if (ex->file && ex->file[0] != '<') {
        const char *slash = NULL;
        for (const char *p = ex->file; *p; p++) {
            if (*p == '/' || *p == '\\') {
                slash = p;
            }
        }
        if (slash) {
            join_dir_file(ex->file, (size_t)(slash - ex->file), rel, resolved);
            if (probe_file(resolved->data)) {
                return true;
            }
        } else if (probe_file(rel)) {
            sbuf_puts(resolved, rel);
            return true;
        }
    } else if (probe_file(rel)) {
        sbuf_puts(resolved, rel);
        return true;
    }
    if (ex->opt && ex->opt->preproc.include_dirs) {
        for (int i = 0; i < ex->opt->preproc.n_include_dirs; i++) {
            const char *dir = ex->opt->preproc.include_dirs[i];
            if (!dir || !dir[0]) {
                continue;
            }
            join_dir_file(dir, strlen(dir), rel, resolved);
            if (probe_file(resolved->data)) {
                return true;
            }
        }
    }
    return false;
}

static bool read_file_all(Exec *ex, const char *path, SBuf *out, int line, int col,
                          bool *limit_failed) {
    *limit_failed = false;
    FILE *fp = fopen_utf8(path, "rb");
    if (!fp) {
        return false;
    }
    unsigned long long max_in = ex->opt ? ex->opt->preproc.max_input_bytes : 0;
    unsigned long long max_ln = ex->opt ? ex->opt->preproc.max_line_bytes : 0;
    unsigned long long total = 0;
    char buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, fp)) > 0) {
        total += (unsigned long long)n;
        if (max_in > 0 && total > max_in) {
            fclose(fp);
            *limit_failed = true;
            exec_fail(ex, line, col, "IO008",
                      "input file '%s' exceeds --max-input-bytes limit (%llu bytes)", path, max_in);
            return false;
        }
        sbuf_putn(out, buf, n);
    }
    bool ok = !ferror(fp);
    fclose(fp);
    if (!ok) {
        return false;
    }
    if (max_ln > 0) {
        const char *text = out->data ? out->data : "";
        size_t lno = 1;
        size_t start = 0;
        for (size_t i = 0; i <= out->len; i++) {
            if (i == out->len || text[i] == '\n') {
                size_t end = i;
                if (end > start && text[end - 1] == '\r') {
                    end--;
                }
                if ((unsigned long long)(end - start) > max_ln) {
                    *limit_failed = true;
                    exec_fail(ex, line, col, "IO009",
                              "input line in '%s' line %zu exceeds --max-line-bytes limit "
                              "(%llu bytes)",
                              path, lno, max_ln);
                    return false;
                }
                lno++;
                start = i + 1;
            }
        }
    }
    return true;
}

static bool push_inc_frame(Exec *ex, const char *file, const char *canon, bool is_import, int line,
                           int col) {
    if ((int)ex->n_inc_stack >= ex->max_include) {
        return exec_fail(ex, line, col, "EX057",
                         is_import ? "#import nesting exceeds limit %d"
                                   : "#include nesting exceeds limit %d",
                         ex->max_include);
    }
    if (ex->n_inc_stack == ex->cap_inc_stack) {
        size_t ncap = ex->cap_inc_stack ? ex->cap_inc_stack * 2 : 8;
        ex->inc_stack = (IncludeFrame *)exec_xrealloc(ex->inc_stack, ncap * sizeof *ex->inc_stack);
        ex->cap_inc_stack = ncap;
    }
    ex->inc_stack[ex->n_inc_stack].file = file;
    ex->inc_stack[ex->n_inc_stack].canon = canon;
    ex->inc_stack[ex->n_inc_stack].is_import = is_import;
    ex->inc_stack[ex->n_inc_stack].line = line;
    ex->inc_stack[ex->n_inc_stack].col = col;
    ex->n_inc_stack++;
    return true;
}

static void pop_inc_frame(Exec *ex) {
    if (ex->n_inc_stack > 0) {
        ex->n_inc_stack--;
    }
}

static LangModule *store_child_module(Exec *ex, LangModule *mod) {
    if (ex->n_children == ex->cap_children) {
        size_t ncap = ex->cap_children ? ex->cap_children * 2 : 8;
        ex->children = (LangModule *)exec_xrealloc(ex->children, ncap * sizeof *ex->children);
        ex->cap_children = ncap;
    }
    ex->children[ex->n_children] = *mod;
    return &ex->children[ex->n_children++];
}

static bool exec_include(Exec *ex, const LangStmt *s, Scope *scope, Ctrl *ctrl) {
    const char *raw = s->u.include.path;
    size_t raw_len = raw ? strlen(raw) : 0;
    if (raw_len < 2 || raw[0] != '"' || raw[raw_len - 1] != '"') {
        return exec_fail(ex, s->line, s->col, "EX056", "invalid #include path");
    }
    size_t path_len = raw_len - 2;
    if (path_len == 0) {
        return exec_fail(ex, s->line, s->col, "EX056", "empty #include path");
    }

    char *rel = (char *)exec_xmalloc(path_len + 1);
    memcpy(rel, raw + 1, path_len);
    rel[path_len] = '\0';

    SBuf resolved;
    sbuf_init(&resolved);
    if (!resolve_include_path(ex, rel, &resolved)) {
        bool ok = exec_fail(ex, s->line, s->col, "EX056", "include file '%s' not found", rel);
        free(rel);
        sbuf_free(&resolved);
        return ok;
    }
    free(rel);

    const char *interned_path = lang_pool_intern(ex->pool, resolved.data, resolved.len);
    sbuf_free(&resolved);

    if (!push_inc_frame(ex, ex->file, NULL, false, s->line, s->col)) {
        return false;
    }

    SBuf src;
    sbuf_init(&src);
    bool limit_failed = false;
    if (!read_file_all(ex, interned_path, &src, s->line, s->col, &limit_failed)) {
        pop_inc_frame(ex);
        sbuf_free(&src);
        if (limit_failed) {
            return false;
        }
        return exec_fail(ex, s->line, s->col, "EX056", "cannot read include file '%s'",
                         interned_path);
    }

    lang_ir_add_dep(ex->ir, interned_path);

    LangLexOptions lopt;
    lang_lex_options_init(&lopt);
    if (ex->opt) {
        lopt.nasm = (ex->opt->syntax == TATUM_SYNTAX_NASM);
        lopt.masm = (ex->opt->syntax == TATUM_SYNTAX_MASM);
        lopt.asm86 = (ex->opt->syntax == TATUM_SYNTAX_ASM86 || lopt.masm);
    }

    LangTokVec tv;
    lang_tokvec_init(&tv);
    bool ok = lang_lex(interned_path, src.data ? src.data : "", &lopt, ex->pool, &tv);
    sbuf_free(&src);
    if (!ok) {
        lang_tokvec_free(&tv);
        pop_inc_frame(ex);
        return false;
    }

    LangModule child;
    ok = lang_parse(interned_path, &tv, &child);
    lang_tokvec_free(&tv);
    if (!ok) {
        lang_module_free(&child);
        pop_inc_frame(ex);
        return false;
    }

    LangModule *stored = store_child_module(ex, &child);
    const char *saved_file = ex->file;
    ex->file = interned_path;
    LangStmtList list;
    list.v = stored->v;
    list.n = stored->n;
    ok = exec_list(ex, &list, scope, ctrl);
    ex->file = saved_file;
    pop_inc_frame(ex);
    return ok;
}

/* ================================================================
 * #import (ADR-0241 D3)
 * ================================================================ */

/* Canonical path key: normalize separators, make absolute when the platform
 * canonicalizer is available, collapse '.'/'..', and ASCII-lowercase on Windows. */
static void canonicalize_path(const char *path, SBuf *out) {
    char *abs = tatum_fullpath_utf8(path);
    const char *src = abs ? abs : path;
    SBuf sl;
    sbuf_init(&sl);
    for (const char *p = src; *p; p++) {
        sbuf_putc(&sl, *p == '\\' ? '/' : *p);
    }
    const char *s = sl.data ? sl.data : "";
    size_t n = sl.len;
    size_t *marks = (size_t *)exec_xmalloc((n / 2 + 2) * sizeof *marks);
    size_t nm = 0, i = 0;
    SBuf res;
    sbuf_init(&res);
    bool drive =
        n >= 2 && ((s[0] >= 'A' && s[0] <= 'Z') || (s[0] >= 'a' && s[0] <= 'z')) && s[1] == ':';
    if (drive) {
        sbuf_putc(&res, s[0]);
        sbuf_putc(&res, '/');
        i = (n >= 3 && s[2] == '/') ? 3 : 2;
    } else if (n > 0 && s[0] == '/') {
        sbuf_putc(&res, '/');
        i = 1;
    }
    while (i < n) {
        while (i < n && s[i] == '/') {
            i++;
        }
        size_t st = i;
        while (i < n && s[i] != '/') {
            i++;
        }
        size_t ln = i - st;
        if (ln == 0 || (ln == 1 && s[st] == '.')) {
            continue;
        }
        if (ln == 2 && s[st] == '.' && s[st + 1] == '.') {
            if (nm > 0) {
                res.len = marks[--nm];
                res.data[res.len] = '\0';
            }
            continue;
        }
        marks[nm++] = res.len;
        if (res.len > 0 && res.data[res.len - 1] != '/') {
            sbuf_putc(&res, '/');
        }
        sbuf_putn(&res, s + st, ln);
    }
    if (res.len == 0) {
        sbuf_putc(&res, '/');
    }
    free(marks);
    sbuf_free(&sl);
    free(abs);
#ifdef _WIN32
    for (size_t k = 0; k < res.len; k++) {
        if (res.data[k] >= 'A' && res.data[k] <= 'Z') {
            res.data[k] = (char)(res.data[k] - 'A' + 'a');
        }
    }
#endif
    *out = res;
}

/* Derive the default alias from the filename stem; false if not a legal identifier. */
static bool derive_import_alias(const char *path, SBuf *out) {
    const char *base = path;
    for (const char *p = path; *p; p++) {
        if (*p == '/' || *p == '\\') {
            base = p + 1;
        }
    }
    const char *dot = strrchr(base, '.');
    size_t len = (dot && dot != base) ? (size_t)(dot - base) : strlen(base);
    if (len == 0) {
        return false;
    }
    char c0 = base[0];
    if (!((c0 >= 'A' && c0 <= 'Z') || (c0 >= 'a' && c0 <= 'z') || c0 == '_')) {
        return false;
    }
    for (size_t k = 1; k < len; k++) {
        char c = base[k];
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
              c == '_')) {
            return false;
        }
    }
    sbuf_putn(out, base, len);
    return true;
}

static ImportMod *find_import(const Exec *ex, const char *canon) {
    for (size_t i = 0; i < ex->n_imports; i++) {
        if (strcmp(ex->imports[i]->canon, canon) == 0) {
            return ex->imports[i];
        }
    }
    return NULL;
}

static ImportMod *new_import(Exec *ex, const char *canon, const char *path) {
    ImportMod *m = (ImportMod *)exec_xmalloc(sizeof *m);
    memset(m, 0, sizeof *m);
    m->canon = canon;
    m->path = path;
    scope_init(&m->scope, NULL);
    lang_module_init(&m->module);
    if (ex->n_imports == ex->cap_imports) {
        size_t ncap = ex->cap_imports ? ex->cap_imports * 2 : 8;
        ex->imports = (ImportMod **)exec_xrealloc(ex->imports, ncap * sizeof *ex->imports);
        ex->cap_imports = ncap;
    }
    ex->imports[ex->n_imports++] = m;
    return m;
}

static bool import_active_cycle(const Exec *ex, const char *canon) {
    for (size_t i = ex->n_inc_stack; i > 0; i--) {
        const IncludeFrame *f = &ex->inc_stack[i - 1];
        if (f->is_import && f->canon && strcmp(f->canon, canon) == 0) {
            return true;
        }
    }
    return false;
}

static bool bind_import_alias(Exec *ex, Scope *scope, const char *alias, ImportMod *mod, int line,
                              int col) {
    Binding *existing = scope_find_local(scope, alias);
    if (existing) {
        /* Re-importing the same module under the same alias in the same scope is idempotent. */
        if (existing->val.kind == LVAL_IMPORT && existing->val.import == mod) {
            return true;
        }
        return exec_fail(ex, line, col, "EX062",
                         "import alias '%s' collides with an existing name in this scope", alias);
    }
    if (find_macro(ex, alias) || find_expr(ex, alias)) {
        return exec_fail(ex, line, col, "EX062",
                         "import alias '%s' collides with an existing name in this scope", alias);
    }
    LVal val;
    memset(&val, 0, sizeof val);
    val.kind = LVAL_IMPORT;
    val.import = mod;
    if (!scope_define(scope, alias, true, val)) {
        return exec_fail(ex, line, col, "EX062",
                         "import alias '%s' collides with an existing name in this scope", alias);
    }
    return true;
}

static bool exec_import(Exec *ex, const LangStmt *s, Scope *scope, Ctrl *ctrl) {
    const char *raw = s->u.import.path;
    size_t raw_len = raw ? strlen(raw) : 0;
    if (raw_len < 2 || raw[0] != '"' || raw[raw_len - 1] != '"') {
        return exec_fail(ex, s->line, s->col, "EX056", "invalid #import path");
    }
    size_t path_len = raw_len - 2;
    if (path_len == 0) {
        return exec_fail(ex, s->line, s->col, "EX056", "empty #import path");
    }

    char *rel = (char *)exec_xmalloc(path_len + 1);
    memcpy(rel, raw + 1, path_len);
    rel[path_len] = '\0';

    SBuf resolved;
    sbuf_init(&resolved);
    if (!resolve_include_path(ex, rel, &resolved)) {
        bool ok = exec_fail(ex, s->line, s->col, "EX056", "import file '%s' not found", rel);
        free(rel);
        sbuf_free(&resolved);
        return ok;
    }
    free(rel);

    const char *interned_path = lang_pool_intern(ex->pool, resolved.data, resolved.len);

    SBuf key;
    sbuf_init(&key);
    canonicalize_path(interned_path, &key);
    const char *canon = lang_pool_intern(ex->pool, key.data ? key.data : "", key.len);
    sbuf_free(&key);
    sbuf_free(&resolved);

    if (import_active_cycle(ex, canon)) {
        return exec_fail(ex, s->line, s->col, "EX060", "cyclic #import of '%s'", interned_path);
    }

    const char *alias = s->u.import.alias;
    if (!alias) {
        SBuf derived;
        sbuf_init(&derived);
        if (!derive_import_alias(interned_path, &derived)) {
            sbuf_free(&derived);
            return exec_fail(ex, s->line, s->col, "EX059",
                             "cannot derive a valid identifier alias from import file '%s'",
                             interned_path);
        }
        alias = lang_pool_intern(ex->pool, derived.data ? derived.data : "", derived.len);
        sbuf_free(&derived);
    }

    ImportMod *mod = find_import(ex, canon);
    if (mod) {
        lang_ir_add_dep(ex->ir, interned_path);
    } else {
        if (!push_inc_frame(ex, ex->file, canon, true, s->line, s->col)) {
            return false;
        }
        SBuf src;
        sbuf_init(&src);
        bool limit_failed = false;
        if (!read_file_all(ex, interned_path, &src, s->line, s->col, &limit_failed)) {
            pop_inc_frame(ex);
            sbuf_free(&src);
            if (limit_failed) {
                return false;
            }
            return exec_fail(ex, s->line, s->col, "EX056", "cannot read import file '%s'",
                             interned_path);
        }
        lang_ir_add_dep(ex->ir, interned_path);

        LangLexOptions lopt;
        lang_lex_options_init(&lopt);
        if (ex->opt) {
            lopt.nasm = (ex->opt->syntax == TATUM_SYNTAX_NASM);
            lopt.masm = (ex->opt->syntax == TATUM_SYNTAX_MASM);
            lopt.asm86 = (ex->opt->syntax == TATUM_SYNTAX_ASM86 || lopt.masm);
        }

        LangTokVec tv;
        lang_tokvec_init(&tv);
        bool ok = lang_lex(interned_path, src.data ? src.data : "", &lopt, ex->pool, &tv);
        sbuf_free(&src);
        if (!ok) {
            lang_tokvec_free(&tv);
            pop_inc_frame(ex);
            return false;
        }

        mod = new_import(ex, canon, interned_path);
        ok = lang_parse(interned_path, &tv, &mod->module);
        lang_tokvec_free(&tv);
        if (!ok) {
            lang_module_free(&mod->module);
            pop_inc_frame(ex);
            return false;
        }

        const char *saved_file = ex->file;
        ImportMod *saved_mod = ex->cur_mod;
        bool saved_loading = ex->loading_import;
        ex->file = interned_path;
        ex->cur_mod = mod;
        ex->loading_import = true;
        LangStmtList list;
        list.v = mod->module.v;
        list.n = mod->module.n;
        ok = exec_list(ex, &list, &mod->scope, ctrl);
        ex->file = saved_file;
        ex->cur_mod = saved_mod;
        ex->loading_import = saved_loading;
        pop_inc_frame(ex);
        if (!ok) {
            return false;
        }
    }

    return bind_import_alias(ex, scope, alias, mod, s->line, s->col);
}

static bool exec_while(Exec *ex, const LangStmt *s, Scope *scope, Ctrl *ctrl) {
    size_t count = 0;

    ex->loop_depth++;
    for (;;) {
        int64_t cond;
        if (!eval_expr_int(ex, s->u.while_stmt.cond, scope, &cond)) {
            ex->loop_depth--;
            return false;
        }
        if (!cond) {
            break;
        }
        if (count >= (size_t)ex->max_rep) {
            ex->loop_depth--;
            return exec_fail(ex, s->line, s->col, "EX042", "loop iteration count exceeds limit %d",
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

static bool exec_repeat(Exec *ex, const LangStmt *s, Scope *scope, Ctrl *ctrl) {
    int64_t n;

    if (!eval_expr_int(ex, s->u.repeat_stmt.count, scope, &n)) {
        return false;
    }
    if (n < 0) {
        return exec_fail(ex, s->line, s->col, "EX043",
                         "repeat count must be non-negative (got %lld)", (long long)n);
    }
    if (n > (int64_t)ex->max_rep) {
        return exec_fail(ex, s->line, s->col, "EX042", "repeat count %lld exceeds limit %d",
                         (long long)n, ex->max_rep);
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

static bool exec_for_iter(Exec *ex, const LangStmt *s, Scope *scope, LVal val, Ctrl *ctrl) {
    Scope iter;
    scope_init(&iter, scope);
    bool ok = define_value(ex, &iter, s->u.for_stmt.var, true, val, s->line, s->col);
    if (ok) {
        ok = exec_block(ex, &s->u.for_stmt.body, &iter, ctrl);
    }
    scope_free(&iter);
    return ok;
}

static bool exec_for(Exec *ex, const LangStmt *s, Scope *scope, Ctrl *ctrl) {
    const LangSeq *seq = &s->u.for_stmt.seq;
    size_t count = 0;

    ex->loop_depth++;
    if (seq->kind == LANG_SEQ_LIST) {
        for (size_t i = 0; i < seq->n_elems; i++) {
            if (count >= (size_t)ex->max_rep) {
                ex->loop_depth--;
                return exec_fail(ex, s->line, s->col, "EX042",
                                 "loop iteration count exceeds limit %d", ex->max_rep);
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
        if (!eval_expr_int(ex, seq->start, scope, &start) ||
            !eval_expr_int(ex, seq->stop, scope, &stop)) {
            ex->loop_depth--;
            return false;
        }
        if (seq->step && !eval_expr_int(ex, seq->step, scope, &step)) {
            ex->loop_depth--;
            return false;
        }
        if (step == 0) {
            ex->loop_depth--;
            return exec_fail(ex, s->line, s->col, "EX044", "for step must not be zero");
        }
        int64_t v = start;
        for (;;) {
            if (step > 0 ? v >= stop : v <= stop) {
                break;
            }
            if (count >= (size_t)ex->max_rep) {
                ex->loop_depth--;
                return exec_fail(ex, s->line, s->col, "EX042",
                                 "loop iteration count exceeds limit %d", ex->max_rep);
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
            return exec_fail(ex, s->line, s->col, "EX045", "for sequence '%s' is not a token list",
                             src->u.text);
        }
        bool trailing = false;
        size_t n_elems = 0;
        TokSlice *elems = exec_split_args(b->val.toks, b->val.n_toks, &n_elems, &trailing);
        (void)trailing;
        for (size_t i = 0; i < n_elems; i++) {
            if (count >= (size_t)ex->max_rep) {
                free(elems);
                ex->loop_depth--;
                return exec_fail(ex, s->line, s->col, "EX042",
                                 "loop iteration count exceeds limit %d", ex->max_rep);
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
        LVal val;

        if (!eval_expr(ex, s->u.binding.value, scope, &val)) {
            return false;
        }
        if (!scope_define(scope, s->u.binding.name, s->kind == LANG_STMT_CONST, val)) {
            return exec_fail(ex, s->line, s->col, "EX016", "redefinition of '%s'",
                             s->u.binding.name);
        }
        return true;
    }

    case LANG_STMT_ASSIGN: {
        Binding *b = scope_find(scope, s->u.binding.name);
        if (!b) {
            return exec_fail(ex, s->line, s->col, "EX046", "assignment to undefined name '%s'",
                             s->u.binding.name);
        }
        if (b->is_const) {
            return exec_fail(ex, s->line, s->col, "EX047", "cannot assign to '%s'",
                             s->u.binding.name);
        }
        if (b->val.kind != LVAL_INT && b->val.kind != LVAL_STR && b->val.kind != LVAL_FLOAT) {
            return exec_fail(ex, s->line, s->col, "EX047", "cannot assign to '%s'",
                             s->u.binding.name);
        }
        LVal v;
        if (!eval_expr(ex, s->u.binding.value, scope, &v)) {
            return false;
        }
        b->val = v;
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
        if (!eval_expr_int(ex, s->u.if_stmt.cond, scope, &cond)) {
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
            return exec_fail(ex, s->line, s->col, "EX050", "#continue outside loop");
        }
        *ctrl = CTRL_CONTINUE;
        return true;

    case LANG_STMT_RETURN:
        if (!ex->mctx) {
            return exec_fail(ex, s->line, s->col, "EX051", "#return outside #macro");
        }
        *ctrl = CTRL_RETURN;
        return true;

    case LANG_STMT_INCLUDE:
        return exec_include(ex, s, scope, ctrl);

    case LANG_STMT_IMPORT:
        return exec_import(ex, s, scope, ctrl);

    case LANG_STMT_ASSERT:
        return exec_assert(ex, s, scope);

    case LANG_STMT_STRUCT:
        return exec_struct_stmt(ex, s, scope);

    case LANG_STMT_RAW:
        return exec_raw(ex, s, scope, ctrl);
    }

    return exec_fail(ex, s->line, s->col, "EX022", "unsupported statement");
}

static bool exec_list(Exec *ex, const LangStmtList *list, Scope *scope, Ctrl *ctrl) {
    *ctrl = CTRL_NORMAL;
    for (size_t i = 0; i < list->n; i++) {
        Ctrl c;
        /* 语句硬上限（P27-M5）：EX068 已由 lang_ir_push_at 报出，这里停止
         * 整趟执行，不再继续展开后续语句。 */
        if (ex->ir->overflow) {
            return false;
        }
        if (!exec_stmt(ex, list->v[i], scope, &c)) {
            /* 语句硬上限（P27-M5）：溢出后停止整趟执行，不再继续展开。 */
            if (ex->ir->overflow) {
                return false;
            }
            /* 恢复（ADR-0039 D4）：跳过这条语句继续。可行前提是失败路径
             * 都已 scope_free/pop_frame 解退（call_macro 逐路径检查）。 */
            if (diag_over_limit()) {
                return false;
            }
            continue;
        }
        /* 溢出发生在最后一条语句时，循环不会再回到顶部检查。 */
        if (ex->ir->overflow) {
            return false;
        }
        if (c != CTRL_NORMAL) {
            *ctrl = c;
            return true;
        }
    }
    return true;
}

bool exec_block(Exec *ex, const LangStmtList *list, Scope *parent, Ctrl *ctrl) {
    Scope scope;
    scope_init(&scope, parent);
    bool ok = exec_list(ex, list, &scope, ctrl);
    scope_free(&scope);
    return ok;
}

/* ================================================================
 * 入口与清理
 * ================================================================ */

static void free_def_lists(MacroDefNode *m, ExprDefNode *e) {
    while (m) {
        MacroDefNode *next = m->next;
        free(m->d.locals); /* 名字全部借用池 */
        free(m);
        m = next;
    }
    while (e) {
        ExprDefNode *next = e->next;
        free(e); /* 名字借用池 */
        e = next;
    }
}

static void free_defs(Exec *ex) {
    free_def_lists(ex->macros, ex->exprs);
    ex->macros = NULL;
    ex->exprs = NULL;
}

/* ================================================================
 * 命令行 -D 定义注入（ADR-0260 D7）
 * ================================================================
 * 仅原生 tatum 方言消费 `-D NAME[=VALUE]`：在顶层语句执行前，把每个定义
 * 以顶层 `#const NAME VALUE` 的形式注入全局作用域。值复用 tatum 原生整数
 * 语法（十进制/0x/0b/0o，可带正负号），缺省为 1；同一名字重复给出时后者
 * 覆盖前者（与 preproc 的 -D 保持一致）。名字必须符合 tatum 标识符规则
 * （[A-Za-z_][A-Za-z0-9_]*），因为它将作为 `#const` 的名称被绑定。 */
static bool inject_cmdline_defines(Exec *ex, const TatumOptions *opt) {
    if (!opt || opt->syntax != TATUM_SYNTAX_TATUM || opt->preproc.n_defines == 0) {
        return true;
    }
    for (int i = 0; i < opt->preproc.n_defines; i++) {
        const char *def = opt->preproc.defines[i];
        const char *eq = strchr(def, '=');
        size_t name_len = eq ? (size_t)(eq - def) : strlen(def);
        const char *value = eq ? eq + 1 : "1";
        bool neg = false;
        int64_t v;

        if (name_len == 0 || !((def[0] >= 'A' && def[0] <= 'Z') ||
                               (def[0] >= 'a' && def[0] <= 'z') || def[0] == '_')) {
            diag_error_c("CL002", NULL, 0, "invalid name '%.*s' in -D option", (int)name_len, def);
            return false;
        }
        for (size_t k = 1; k < name_len; k++) {
            char c = def[k];
            if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                  c == '_')) {
                diag_error_c("CL002", NULL, 0, "invalid name '%.*s' in -D option", (int)name_len,
                             def);
                return false;
            }
        }
        if (*value == '-') {
            neg = true;
            value++;
        } else if (*value == '+') {
            value++;
        }
        if (!lang_parse_int(value, &v)) {
            diag_error_c("CL002", NULL, 0, "invalid integer value '%s' in -D option",
                         eq ? eq + 1 : "1");
            return false;
        }
        if (neg) {
            v = -v;
        }

        const char *name = lang_pool_intern(ex->pool, def, name_len);
        LVal val;
        memset(&val, 0, sizeof val);
        val.kind = LVAL_INT;
        val.i = v;
        Binding *existing = scope_find_local(&ex->global, name);
        if (existing) {
            existing->is_const = true;
            existing->val = val; /* 重复定义：后者覆盖前者 */
        } else if (!scope_define(&ex->global, name, true, val)) {
            return exec_fail(ex, 0, 0, "EX016", "redefinition of '%s'", name);
        }
    }
    return true;
}

bool lang_exec(const char *file, const LangModule *mod, const TatumOptions *opt, LangPool *pool,
               LangIr *out) {
    Exec ex;
    LangStmtList top;

    memset(&ex, 0, sizeof ex);
    ex.file = file ? file : "<input>";
    ex.opt = opt;
    ex.pool = pool;
    ex.ir = out;
    ex.own_srcmap = out->srcmap.n == 0;
    ex.max_depth =
        (opt && opt->preproc.max_depth > 0) ? opt->preproc.max_depth : TATUM_DEFAULT_MAX_DEPTH;
    ex.max_rep = (opt && opt->preproc.max_rep > 0) ? opt->preproc.max_rep : TATUM_DEFAULT_MAX_REP;
    ex.max_include = (opt && opt->preproc.max_include > 0) ? opt->preproc.max_include
                                                           : TATUM_DEFAULT_MAX_INCLUDE;
    ex.serial = 1;
    scope_init(&ex.global, NULL);
    if (file && file[0] && file[0] != '<') {
        lang_ir_add_dep(out, lang_pool_intern(pool, file, strlen(file)));
    }

    top.v = mod->v;
    top.n = mod->n;

    /* ADR-0260 D7：先把 -D 定义以顶层 #const 注入全局作用域，再执行主体。 */
    if (!inject_cmdline_defines(&ex, opt)) {
        scope_free(&ex.global);
        free_defs(&ex);
        return false;
    }

    diag_set_trace(exec_trace, &ex);
    Ctrl ctrl = CTRL_NORMAL;
    int before = diag_error_count();
    bool ok = exec_list(&ex, &top, &ex.global, &ctrl);
    diag_set_trace(NULL, NULL);

    scope_free(&ex.global);
    exec_struct_free(&ex);
    free_defs(&ex);
    for (size_t i = 0; i < ex.n_children; i++) {
        lang_module_free(&ex.children[i]);
    }
    free(ex.children);
    for (size_t i = 0; i < ex.n_imports; i++) {
        ImportMod *m = ex.imports[i];
        free_def_lists(m->macros, m->exprs);
        scope_free(&m->scope);
        lang_module_free(&m->module);
        free(m);
    }
    free(ex.imports);
    free(ex.inc_stack);
    free(ex.stack);
    /* 恢复后 IR 缺语句、结构不再可信，有错即失败，不交给汇编（D1）。 */
    return ok && diag_error_count() == before;
}
