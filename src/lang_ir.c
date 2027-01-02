/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "lang_ir.h"

#include "compat.h"
#include "diag.h"
#include "lang_ast.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

#if defined(_MSC_VER)
#define LANG_IR_TLS __declspec(thread)
#else
#define LANG_IR_TLS _Thread_local
#endif

static LANG_IR_TLS const LangSrcMark *t_active_mark;
static LANG_IR_TLS const LangIr *t_active_ir;
static LANG_IR_TLS int t_active_exp;

void lang_srcmap_set_active(const LangSrcMark *mk) { t_active_mark = mk; }

bool lang_srcmap_active_has_macro(void) {
    const LangSrcMark *mk = t_active_mark;
    return mk && (mk->in_macro || mk->chain != NULL || mk->defs.n > 0);
}

int lang_exp_push(LangIr *ir, const LangExpNode *node) {
    if (!ir || !node) {
        return 0;
    }
    if (ir->exp_pool.n == ir->exp_pool.cap) {
        size_t ncap = ir->exp_pool.cap ? ir->exp_pool.cap * 2 : 8;
        LangExpNode *nv = (LangExpNode *)realloc(ir->exp_pool.v, ncap * sizeof *nv);
        if (!nv) {
            diag_oom();
        }
        ir->exp_pool.v = nv;
        ir->exp_pool.cap = ncap;
    }
    ir->exp_pool.v[ir->exp_pool.n] = *node;
    ir->exp_pool.n++;
    return (int)ir->exp_pool.n;
}

const LangExpNode *lang_exp_node(const LangIr *ir, int exp_id) {
    if (!ir || exp_id <= 0 || (size_t)exp_id > ir->exp_pool.n) {
        return NULL;
    }
    return &ir->exp_pool.v[exp_id - 1];
}

void lang_exp_set_active(const LangIr *ir, int exp_id) {
    if (!ir || exp_id <= 0) {
        t_active_ir = NULL;
        t_active_exp = 0;
        return;
    }
    t_active_ir = ir;
    t_active_exp = exp_id;
}

void lang_ir_set_exp(LangIr *ir, int exp_id) {
    if (ir && ir->n > 0) {
        ir->v[ir->n - 1].exp_id = exp_id;
    }
}

static void exp_defs_trace(const LangIr *ir, int exp_id) {
    const LangExpNode *n = lang_exp_node(ir, exp_id);
    if (!n) {
        return;
    }
    if (n->parent > 0) {
        exp_defs_trace(ir, n->parent);
    }
    diag_note_c_at("PP105", n->def_file, n->def_line, 0, "from macro '%s' defined here",
                   n->name ? n->name : "?");
}

void lang_exp_trace(void) {
    const LangIr *ir = t_active_ir;
    int id = t_active_exp;
    if (!ir || id <= 0 || !lang_exp_node(ir, id)) {
        return;
    }
    /* Pool coordinates are already source coordinates: detach the remap hook
     * while emitting notes (same technique as lang_srdefs_trace). */
    DiagRemapFn saved = NULL;
    void *saved_user = NULL;
    diag_get_remap(&saved, &saved_user);
    diag_set_remap(NULL, NULL);
    for (int cur = id; cur > 0;) {
        const LangExpNode *n = lang_exp_node(ir, cur);
        if (!n) {
            break;
        }
        diag_note_c_at("EX015", n->call_file, n->call_line, n->call_col,
                       "in expansion of #macro '%s'", n->name ? n->name : "?");
        cur = n->parent;
    }
    exp_defs_trace(ir, id);
    diag_set_remap(saved, saved_user);
}

int lang_ir_debug_line(const LangIr *ir, size_t stmt_index) {
    if (!ir || stmt_index >= ir->n) {
        return 0;
    }
    const LangIrStmt *s = &ir->v[stmt_index];
    const LangSrcMark *mk = lang_srcmap_find(&ir->srcmap, s->line);
    if (mk && mk->src_line > 0) {
        return mk->src_line;
    }
    if (s->exp_id > 0) {
        const LangExpNode *n = lang_exp_node(ir, s->exp_id);
        const LangExpNode *outer = n;
        while (n && n->parent > 0) {
            const LangExpNode *p = lang_exp_node(ir, n->parent);
            if (!p) {
                break;
            }
            n = p;
            outer = p;
        }
        if (outer && outer->call_line > 0) {
            return outer->call_line;
        }
    }
    return s->line;
}

const char *lang_ir_debug_file(const LangIr *ir, size_t stmt_index) {
    if (!ir || stmt_index >= ir->n) {
        return NULL;
    }
    const LangIrStmt *s = &ir->v[stmt_index];
    const LangSrcMark *mk = lang_srcmap_find(&ir->srcmap, s->line);
    if (mk && mk->src_line > 0 && mk->file && mk->file[0]) {
        return mk->file;
    }
    return NULL;
}

void lang_srdefs_trace(void) {
    const LangSrcMark *mk = t_active_mark;
    if (!mk || mk->defs.n == 0) {
        return;
    }
    /* `#def` 里已经是源坐标；remap 再跑一次会把它当中转行号换掉
     * （ADR-0098 D4）。发出这批 note 期间临时摘掉钩子，发完装回。 */
    DiagRemapFn saved = NULL;
    void *saved_user = NULL;
    diag_get_remap(&saved, &saved_user);
    diag_set_remap(NULL, NULL);
    for (size_t i = mk->defs.n; i > 0; i--) {
        const LangMacroDef *d = &mk->defs.v[i - 1];
        diag_note_c_at("PP105", d->file, d->line, 0, "from macro '%s' defined here", d->name);
    }
    diag_set_remap(saved, saved_user);
}

void lang_ir_init(LangIr *ir) {
    ir->v = NULL;
    ir->n = 0;
    ir->cap = 0;
    ir->srcmap.v = NULL;
    ir->srcmap.n = 0;
    ir->srcmap.cap = 0;
    ir->deps = NULL;
    ir->n_deps = 0;
    ir->cap_deps = 0;
    ir->exp_pool.v = NULL;
    ir->exp_pool.n = 0;
    ir->exp_pool.cap = 0;
    ir->max_stmts = LANG_IR_MAX_STMTS;
    ir->overflow = false;
}

void lang_srcmap_push(LangSrcMap *m, int pp_line, int src_line, const char *file, const char *chain,
                      bool in_macro, const LangMacroDef *defs, size_t n_defs,
                      const LangMacroAt *ats, size_t n_ats) {
    if (m->n == m->cap) {
        size_t ncap = m->cap ? m->cap * 2 : 16;
        LangSrcMark *nv = (LangSrcMark *)realloc(m->v, ncap * sizeof *nv);
        if (!nv) {
            diag_oom();
        }
        m->v = nv;
        m->cap = ncap;
    }
    LangSrcMark *mk = &m->v[m->n];
    mk->pp_line = pp_line;
    mk->src_line = src_line;
    mk->file = file;
    mk->chain = chain;
    mk->in_macro = in_macro;
    mk->defs.v = NULL;
    mk->defs.n = mk->defs.cap = 0;
    if (n_defs) {
        LangMacroDef *nd = (LangMacroDef *)malloc(n_defs * sizeof *nd);
        if (!nd) {
            diag_oom();
        }
        memcpy(nd, defs, n_defs * sizeof *nd);
        mk->defs.v = nd;
        mk->defs.n = mk->defs.cap = n_defs;
    }
    mk->ats.v = NULL;
    mk->ats.n = mk->ats.cap = 0;
    if (n_ats) {
        LangMacroAt *na = (LangMacroAt *)malloc(n_ats * sizeof *na);
        if (!na) {
            diag_oom();
        }
        memcpy(na, ats, n_ats * sizeof *na);
        mk->ats.v = na;
        mk->ats.n = mk->ats.cap = n_ats;
    }
    m->n++;
}

void lang_srcmap_clear(LangSrcMap *m) {
    if (!m) {
        return;
    }
    for (size_t i = 0; i < m->n; i++) {
        free(m->v[i].defs.v);
        free(m->v[i].ats.v);
    }
    free(m->v);
    m->v = NULL;
    m->n = 0;
    m->cap = 0;
}

const LangSrcMark *lang_srcmap_find(const LangSrcMap *m, int pp_line) {
    /* 标记在输入里递增出现，但宏/元语句重排后查询顺序不保证，用二分。 */
    size_t lo = 0, hi = m->n;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (m->v[mid].pp_line <= pp_line) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return lo ? &m->v[lo - 1] : NULL;
}

void lang_ir_free(LangIr *ir) {
    for (size_t i = 0; i < ir->n; i++) {
        if (ir->v[i].owned) {
            lang_toklist_free(ir->v[i].v, ir->v[i].n);
        }
    }
    free(ir->v);
    ir->v = NULL;
    ir->n = 0;
    ir->cap = 0;
    lang_srcmap_clear(&ir->srcmap); /* 标记文本借用池，只释放数组 */
    free(ir->deps);
    ir->deps = NULL;
    ir->n_deps = 0;
    ir->cap_deps = 0;
    free(ir->exp_pool.v);
    ir->exp_pool.v = NULL;
    ir->exp_pool.n = 0;
    ir->exp_pool.cap = 0;
}

/* 语句硬上限（P27-M5）：达到后只报一次 EX068 并置 overflow，执行器看到
 * overflow 即停止遍历。位置取溢出语句的源坐标（已由调用方的 remap 钩子
 * 换算），满足 INV-06。返回 true 表示本条不能再追加。 */
static bool lang_ir_cap_hit(LangIr *ir, const char *file, int line, int col) {
    if (ir->n < ir->max_stmts) {
        return false;
    }
    if (!ir->overflow) {
        ir->overflow = true;
        diag_error_c_at("EX068", file, line, col,
                        "IR statement limit exceeded (%zu); expansion stopped", ir->max_stmts);
    }
    return true;
}

void lang_ir_push_at(LangIr *ir, const char *file, LangTok *toks, size_t n, int line, int col) {
    if (n == 0) {
        lang_toklist_free(toks, n);
        return;
    }
    if (lang_ir_cap_hit(ir, file, line, col)) {
        lang_toklist_free(toks, n);
        return;
    }
    if (ir->n == ir->cap) {
        size_t ncap = ir->cap ? ir->cap * 2 : 16;
        LangIrStmt *nv = (LangIrStmt *)realloc(ir->v, ncap * sizeof *nv);
        if (!nv) {
            lang_toklist_free(toks, n);
            diag_oom();
        }
        ir->v = nv;
        ir->cap = ncap;
    }
    ir->v[ir->n].v = toks;
    ir->v[ir->n].n = n;
    ir->v[ir->n].file = file;
    ir->v[ir->n].line = line;
    ir->v[ir->n].col = col;
    ir->v[ir->n].owned = true;
    ir->v[ir->n].exp_id = 0;
    ir->v[ir->n].is_assert = false;
    ir->v[ir->n].assert_msg = NULL;
    ir->v[ir->n].assert_sec = -1;
    ir->v[ir->n].assert_off = 0;
    ir->n++;
}

void lang_ir_push_assert_at(LangIr *ir, const char *file, LangTok *toks, size_t n, const char *msg,
                            int line, int col) {
    size_t before = ir->n;
    lang_ir_push_at(ir, file, toks, n, line, col);
    if (ir->n > before) {
        ir->v[ir->n - 1].is_assert = true;
        ir->v[ir->n - 1].assert_msg = msg;
    }
}

void lang_ir_push(LangIr *ir, LangTok *toks, size_t n, int line, int col) {
    lang_ir_push_at(ir, NULL, toks, n, line, col);
}

void lang_ir_push_slice_at(LangIr *ir, const char *file, const LangTok *toks, size_t n, int line,
                           int col) {
    size_t before;

    if (n == 0) {
        return;
    }
    /* 别名语句的数组归调用方：达到上限时不能走 push_at 的释放路径。 */
    if (lang_ir_cap_hit(ir, file, line, col)) {
        return;
    }
    before = ir->n;
    lang_ir_push_at(ir, file, (LangTok *)toks, n, line, col); /* 数组不归 IR */
    if (ir->n > before) {
        ir->v[ir->n - 1].owned = false;
    }
}

void lang_ir_push_slice(LangIr *ir, const LangTok *toks, size_t n, int line, int col) {
    lang_ir_push_slice_at(ir, NULL, toks, n, line, col);
}

void lang_ir_add_dep(LangIr *ir, const char *path) {
    if (!ir || !path || !path[0]) {
        return;
    }
    for (size_t i = 0; i < ir->n_deps; i++) {
        if (strcmp(ir->deps[i], path) == 0) {
            return;
        }
    }
    if (ir->n_deps == ir->cap_deps) {
        size_t ncap = ir->cap_deps ? ir->cap_deps * 2 : 8;
        const char **nd = (const char **)realloc(ir->deps, ncap * sizeof *nd);
        if (!nd) {
            diag_oom();
        }
        ir->deps = nd;
        ir->cap_deps = ncap;
    }
    ir->deps[ir->n_deps++] = path;
}

void lang_ir_render(const LangIr *ir, SBuf *out) {
    for (size_t i = 0; i < ir->n; i++) {
        const LangIrStmt *s = &ir->v[i];
        for (size_t j = 0; j < s->n; j++) {
            if (j) {
                sbuf_putc(out, ' ');
            }
            sbuf_puts(out, s->v[j].text);
        }
        sbuf_putc(out, '\n');
    }
}

void lang_srcmap_build(const LangTokVec *tv, LangPool *pool, LangSrcMap *map) {
    size_t i = 0;
    while (i < tv->n) {
        const LangTok *t = &tv->v[i];
        if (t->kind == LANG_TOK_NEWLINE || t->kind == LANG_TOK_SEMI) {
            i++;
            continue;
        }
        if (t->kind != LANG_TOK_PUNCT || strcmp(t->text, "%") != 0) {
            i++;
            continue;
        }
        /* 标记独占一行（pp 写出来的形态）：取「同行、到换行/分号为止」的
         * 切口。链深上限是 8，所以一行不超过十几个记号。 */
        size_t j = i;
        while (j < tv->n && tv->v[j].line == t->line && tv->v[j].kind != LANG_TOK_NEWLINE &&
               tv->v[j].kind != LANG_TOK_SEMI) {
            j++;
        }
        LangSrcMark mk;
        LangSrcMarkStatus st = lang_srcmark_parse(&tv->v[i], j - i, pool, &mk, NULL, NULL);
        if (st == LANG_SRCMARK_BAD) {
            return; /* 停止建表：报错由执行器的 AS240 负责（ADR-0095 D3） */
        }
        if (st == LANG_SRCMARK_OK) {
            mk.pp_line = t->line;
            lang_srcmap_push(map, mk.pp_line, mk.src_line, mk.file, mk.chain, mk.in_macro,
                             mk.defs.v, mk.defs.n, mk.ats.v, mk.ats.n);
            /* push 里 memcpy 过，parse 出来的两组数组在这里释放。 */
            free(mk.defs.v);
            free(mk.ats.v);
        }
        i = j;
    }
}

/* ---------------------------------------------------------------- 位置标记
 * `%line <行> "<文件>" ["<宏>"|"@<轮次>"…]` 的解析（ADR-0063 D4 / ADR-0095
 * D3）。判据只有这一份：建表阶段与执行器共用，文案也只写一次，执行器只
 * 负责把 `LANG_SRCMARK_BAD` 翻成 `AS240`。 */

/* 链深上限：与 preproc 的 MARK_CHAIN_MAX 一致。标记里已经被截断过，这里是
 * 防御性的第二次截断（手写标记可能超长）。 */
#define SRC_CHAIN_MAX 8
#define SRC_CHAIN_DOTS " <- ..."

bool lang_srcmark_looks_like(const LangTok *v, size_t n) {
    return n >= 2 && v[0].kind == LANG_TOK_PUNCT && strcmp(v[0].text, "%") == 0 &&
           v[1].kind == LANG_TOK_IDENT && strcasecmp(v[1].text, "line") == 0;
}

/* 标记里的字符串：剥外层引号后驻留。preproc 写的是原样路径、不做转义，
 * 这里也不解转义——两边保持对称，写进去什么就读回什么。 */
static const char *marker_text(LangPool *pool, const LangTok *t) {
    const char *s = t->text;
    size_t n = strlen(s);
    if (n >= 2 && s[0] == '"' && s[n - 1] == '"') {
        return lang_pool_intern(pool, s + 1, n - 2);
    }
    return lang_pool_intern(pool, s, n);
}

static LangSrcMarkStatus bad(SBuf *err, size_t idx, size_t *bad_idx, const char *fmt,
                             const char *arg) {
    if (bad_idx) {
        *bad_idx = idx;
    }
    if (err) {
        if (arg) {
            sbuf_printf(err, fmt, arg);
        } else {
            sbuf_printf(err, "%s", fmt);
        }
    }
    return LANG_SRCMARK_BAD;
}

/* 标记里的十进制正整数（`[s,e)` 段）。ADR-0106：`#at` 的行号与
 * `@<i>/<n>` 的两段共用这一份判据，`0` 与前导非数字都算坏。 */
static bool marker_dec(const char *s, const char *e, long *out) {
    long v = 0;
    if (s == e) {
        return false;
    }
    for (const char *p = s; p < e; p++) {
        if (*p < '0' || *p > '9') {
            return false;
        }
        v = v * 10 + (*p - '0');
        if (v > INT_MAX) {
            return false;
        }
    }
    *out = v;
    return v >= 1;
}

static bool marker_dec_str(const char *s, long *out) { return marker_dec(s, s + strlen(s), out); }

/* 轮次字段判据：`<i>` 或 `<i>/<n>`，两段都是 >= 1 的十进制数
 * （`@0`、`@2/`、`@2/x` 都算坏标记）。总数这一段落在这里丢掉——清单只
 * 原样显示，不参与计算。 */
static bool marker_iter_ok(const char *raw) {
    long it = 0;
    const char *sl = strchr(raw, '/');
    if (sl) {
        long tot = 0;
        return marker_dec(raw + 1, sl, &it) && marker_dec_str(sl + 1, &tot);
    }
    return marker_dec_str(raw + 1, &it);
}

/* 尾随字段第一趟的收集项（ADR-0106 §7）：一个宏名或一个轮次文本。 */
typedef struct {
    const char *raw; /* 宏名，或 `@` 之后的 `<i>[/<n>]` */
    bool iter;
} MarkerChainItem;

/* 出错路径的统一收尾（`defs` 里的字符串借用 pool，只释放数组）。 */
static void marker_items_free(MarkerChainItem *items, LangMacroAt *ats, LangMacroDefs *defs) {
    free(items);
    free(ats);
    free(defs->v);
    defs->v = NULL;
    defs->n = defs->cap = 0;
}

LangSrcMarkStatus lang_srcmark_parse(const LangTok *v, size_t n, LangPool *pool, LangSrcMark *out,
                                     size_t *bad_idx, SBuf *err) {
    if (!lang_srcmark_looks_like(v, n)) {
        return LANG_SRCMARK_NOT_MARKER;
    }
    if (n < 4) {
        return bad(err, 0, bad_idx,
                   "malformed source marker: expected "
                   "%line <line> \"<file>\" [\"<macro>\"...]",
                   NULL);
    }
    const char *num = v[2].text;
    long line = 0;
    for (const char *p = num; *p; p++) {
        if (*p < '0' || *p > '9') {
            return bad(err, 2, bad_idx,
                       "malformed source marker: line number must be "
                       "decimal, got '%s'",
                       num);
        }
        line = line * 10 + (*p - '0');
        if (line > INT_MAX) {
            return bad(err, 2, bad_idx,
                       "malformed source marker: line number out of "
                       "range, got '%s'",
                       num);
        }
    }
    if (line <= 0) {
        return bad(err, 2, bad_idx,
                   "malformed source marker: line numbers start at 1, "
                   "got '%s'",
                   num);
    }
    if (v[3].kind != LANG_TOK_STRING) {
        return bad(err, 3, bad_idx,
                   "malformed source marker: file name must be a quoted "
                   "string, got '%s'",
                   v[3].text);
    }
    /* 尾随字段：任意多个引号串。三类形态：
     *   宏名 / `@<i>[/<n>]`  —— 展开链（ADR-0064 D1/D4、ADR-0106 D2），
     *                          拼成一条**显示串**给清单用；
     *   `#def` + 三个字段   —— 宏体定义坐标（ADR-0098）；
     *   `#at`  + 两个字段   —— 该层宏的调用点（ADR-0106 D1）。
     * 后两类结构化存进各自数组，不进显示串。
     * `in_macro` 单独记：顶层 `%rep` 的链里只有 `@n`，它的列号在源里
     * 有意义，不能像宏体那样丢掉（D4）。
     *
     * **两趟**：`#at` 出现在链字段之后，一趟边解析边拼串时还拿不到位置，
     * 所以先收集再统一拼（ADR-0106 §7）。 */
    MarkerChainItem *items = NULL;
    size_t n_items = 0, cap_items = 0;
    LangMacroAt *ats = NULL;
    size_t n_ats = 0, cap_ats = 0;
    LangMacroDefs defs = {0};
    bool in_macro = false;
    for (size_t i = 4; i < n; i++) {
        if (v[i].kind != LANG_TOK_STRING) {
            LangSrcMarkStatus st = bad(err, i, bad_idx,
                                       "malformed source marker: macro name "
                                       "must be a quoted string, got '%s'",
                                       v[i].text);
            marker_items_free(items, ats, &defs);
            return st;
        }
        const char *raw = marker_text(pool, &v[i]);
        if (strcmp(raw, "#def") == 0) {
            if (i + 3 >= n || v[i + 1].kind != LANG_TOK_STRING ||
                v[i + 2].kind != LANG_TOK_STRING || v[i + 3].kind != LANG_TOK_STRING) {
                LangSrcMarkStatus st = bad(err, i, bad_idx,
                                           "malformed source marker: #def needs "
                                           "\"<macro>\" \"<file>\" \"<line>\"",
                                           NULL);
                marker_items_free(items, ats, &defs);
                return st;
            }
            const char *lns = marker_text(pool, &v[i + 3]);
            long dl = 0;
            if (!marker_dec_str(lns, &dl)) {
                LangSrcMarkStatus st = bad(err, i + 3, bad_idx,
                                           "malformed source marker: #def line must be "
                                           "decimal and positive, got '%s'",
                                           lns);
                marker_items_free(items, ats, &defs);
                return st;
            }
            in_macro = true;
            if (defs.n < SRC_CHAIN_MAX) {
                if (defs.n == defs.cap) {
                    size_t ncap = defs.cap ? defs.cap * 2 : 4;
                    LangMacroDef *nd = (LangMacroDef *)realloc(defs.v, ncap * sizeof *nd);
                    if (!nd) {
                        diag_oom();
                    }
                    defs.v = nd;
                    defs.cap = ncap;
                }
                defs.v[defs.n].name = marker_text(pool, &v[i + 1]);
                defs.v[defs.n].file = marker_text(pool, &v[i + 2]);
                defs.v[defs.n].line = (int)dl;
                defs.n++;
            }
            i += 3; /* for 循环的下一次 i++ 会跳过这组的三个字段 */
            continue;
        }
        if (strcmp(raw, "#at") == 0) {
            if (i + 2 >= n || v[i + 1].kind != LANG_TOK_STRING ||
                v[i + 2].kind != LANG_TOK_STRING) {
                LangSrcMarkStatus st = bad(err, i, bad_idx,
                                           "malformed source marker: #at "
                                           "needs \"<file>\" \"<line>\"",
                                           NULL);
                marker_items_free(items, ats, &defs);
                return st;
            }
            long al = 0;
            if (!marker_dec_str(marker_text(pool, &v[i + 2]), &al)) {
                LangSrcMarkStatus st = bad(err, i + 2, bad_idx,
                                           "malformed source marker: #at line must be "
                                           "decimal and positive, got '%s'",
                                           v[i + 2].text);
                marker_items_free(items, ats, &defs);
                return st;
            }
            if (n_ats < SRC_CHAIN_MAX) {
                if (n_ats == cap_ats) {
                    size_t ncap = cap_ats ? cap_ats * 2 : 4;
                    LangMacroAt *na = (LangMacroAt *)realloc(ats, ncap * sizeof *na);
                    if (!na) {
                        diag_oom();
                    }
                    ats = na;
                    cap_ats = ncap;
                }
                ats[n_ats].file = marker_text(pool, &v[i + 1]);
                ats[n_ats].line = (int)al;
                n_ats++;
            }
            i += 2;
            continue;
        }
        const bool iter = raw[0] == '@';
        if (iter) {
            if (!marker_iter_ok(raw)) {
                LangSrcMarkStatus st = bad(err, i, bad_idx,
                                           "malformed source marker: %%rep iteration must be "
                                           "\"@<n>\" or \"@<i>/<n>\" with n >= 1, got '%s'",
                                           raw);
                marker_items_free(items, ats, &defs);
                return st;
            }
        } else {
            in_macro = true;
        }
        if (n_items == cap_items) {
            size_t ncap = cap_items ? cap_items * 2 : 8;
            MarkerChainItem *ni = (MarkerChainItem *)realloc(items, ncap * sizeof *ni);
            if (!ni) {
                diag_oom();
            }
            items = ni;
            cap_items = ncap;
        }
        items[n_items].raw = iter ? raw + 1 : raw;
        items[n_items].iter = iter;
        n_items++;
    }

    /* 第二趟：拼显示串。`#at` 按**宏名顺序**消费（`@n` 不占位），与
     * preproc 侧的遍历条件互为补集，所以第 k 个 `#at` 一定配第 k 个宏名。 */
    SBuf chain;
    size_t shown = 0, at_i = 0;
    sbuf_init(&chain);
    for (size_t k = 0; k < n_items; k++) {
        if (shown == SRC_CHAIN_MAX) {
            sbuf_puts(&chain, SRC_CHAIN_DOTS);
            break;
        }
        if (shown++) {
            sbuf_puts(&chain, " <- ");
        }
        if (items[k].iter) {
            sbuf_printf(&chain, "@%s", items[k].raw);
        } else {
            sbuf_printf(&chain, "%%%s", items[k].raw);
            if (at_i < n_ats) {
                sbuf_printf(&chain, " (%s:%d)", ats[at_i].file, ats[at_i].line);
                at_i++;
            }
        }
    }
    free(items);
    const char *chain_text = chain.len ? lang_pool_intern(pool, chain.data, chain.len) : NULL;
    sbuf_free(&chain);

    if (out) {
        out->pp_line = 0; /* 由调用方填（标记语句自己在中间流里的行号） */
        out->src_line = (int)line;
        out->file = marker_text(pool, &v[3]);
        out->chain = chain_text;
        out->in_macro = in_macro;
        out->defs = defs;
        out->ats.v = ats;
        out->ats.n = n_ats;
        out->ats.cap = cap_ats;
    } else {
        free(defs.v);
        free(ats);
    }
    return LANG_SRCMARK_OK;
}
