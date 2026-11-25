#include "lang_ir.h"

#include "compat.h"
#include "diag.h"
#include "lang_ast.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

#if defined(_MSC_VER)
#  define LANG_IR_TLS __declspec(thread)
#else
#  define LANG_IR_TLS _Thread_local
#endif

static LANG_IR_TLS const LangSrcMark *t_active_mark;

void lang_srcmap_set_active(const LangSrcMark *mk) {
    t_active_mark = mk;
}

void lang_srdefs_trace(void) {
    const LangSrcMark *mk = t_active_mark;
    if (!mk || mk->defs.n == 0) {
        return;
    }
    /* `#def` 里已经是源坐标；remap 再跑一次会把它当中转行号换掉
     * （ADR-0098 D4）。发出这批 note 期间临时摘掉钩子，发完装回。 */
    DiagRemapFn saved = NULL;
    void       *saved_user = NULL;
    diag_get_remap(&saved, &saved_user);
    diag_set_remap(NULL, NULL);
    for (size_t i = mk->defs.n; i > 0; i--) {
        const LangMacroDef *d = &mk->defs.v[i - 1];
        diag_note_c_at("PP105", d->file, d->line, 0,
                       "from macro '%s' defined here", d->name);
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
}

void lang_srcmap_push(LangSrcMap *m, int pp_line, int src_line,
                      const char *file, const char *chain, bool in_macro,
                      const LangMacroDef *defs, size_t n_defs) {
    if (m->n == m->cap) {
        size_t       ncap = m->cap ? m->cap * 2 : 16;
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
    m->n++;
}

void lang_srcmap_clear(LangSrcMap *m) {
    if (!m) {
        return;
    }
    for (size_t i = 0; i < m->n; i++) {
        free(m->v[i].defs.v);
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

}

void lang_ir_push(LangIr *ir, LangTok *toks, size_t n, int line, int col) {
    if (n == 0) {
        lang_toklist_free(toks, n);
        return;
    }
    if (ir->n == ir->cap) {
        size_t      ncap = ir->cap ? ir->cap * 2 : 16;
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
    ir->v[ir->n].line = line;
    ir->v[ir->n].col = col;
    ir->v[ir->n].owned = true;
    ir->n++;
}

void lang_ir_push_slice(LangIr *ir, const LangTok *toks, size_t n, int line,
                        int col) {
    if (n == 0) {
        return;
    }
    lang_ir_push(ir, (LangTok *)toks, n, line, col); /* 数组不归 IR */
    ir->v[ir->n - 1].owned = false;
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

void lang_srcmap_build(const LangTokVec *tv, LangPool *pool,
                       LangSrcMap *map) {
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
        while (j < tv->n && tv->v[j].line == t->line &&
               tv->v[j].kind != LANG_TOK_NEWLINE &&
               tv->v[j].kind != LANG_TOK_SEMI) {
            j++;
        }
        LangSrcMark       mk;
        LangSrcMarkStatus st =
            lang_srcmark_parse(&tv->v[i], j - i, pool, &mk, NULL, NULL);
        if (st == LANG_SRCMARK_BAD) {
            return; /* 停止建表：报错由执行器的 AS240 负责（ADR-0095 D3） */
        }
        if (st == LANG_SRCMARK_OK) {
            mk.pp_line = t->line;
            lang_srcmap_push(map, mk.pp_line, mk.src_line, mk.file, mk.chain,
                             mk.in_macro, mk.defs.v, mk.defs.n);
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
    return n >= 2 && v[0].kind == LANG_TOK_PUNCT &&
           strcmp(v[0].text, "%") == 0 && v[1].kind == LANG_TOK_IDENT &&
           strcasecmp(v[1].text, "line") == 0;
}

/* 标记里的字符串：剥外层引号后驻留。preproc 写的是原样路径、不做转义，
 * 这里也不解转义——两边保持对称，写进去什么就读回什么。 */
static const char *marker_text(LangPool *pool, const LangTok *t) {
    const char *s = t->text;
    size_t      n = strlen(s);
    if (n >= 2 && s[0] == '"' && s[n - 1] == '"') {
        return lang_pool_intern(pool, s + 1, n - 2);
    }
    return lang_pool_intern(pool, s, n);
}

static LangSrcMarkStatus bad(SBuf *err, size_t idx, size_t *bad_idx,
                             const char *fmt, const char *arg) {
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

LangSrcMarkStatus lang_srcmark_parse(const LangTok *v, size_t n,
                                     LangPool *pool, LangSrcMark *out,
                                     size_t *bad_idx, SBuf *err) {
    if (!lang_srcmark_looks_like(v, n)) {
        return LANG_SRCMARK_NOT_MARKER;
    }
    if (n < 4) {
        return bad(err, 0, bad_idx,
                   "malformed source marker: expected "
                   "%line <line> \"<file>\" [\"<macro>\"...]", NULL);
    }
    const char *num = v[2].text;
    long        line = 0;
    for (const char *p = num; *p; p++) {
        if (*p < '0' || *p > '9') {
            return bad(err, 2, bad_idx,
                       "malformed source marker: line number must be "
                       "decimal, got '%s'", num);
        }
        line = line * 10 + (*p - '0');
        if (line > INT_MAX) {
            return bad(err, 2, bad_idx,
                       "malformed source marker: line number out of "
                       "range, got '%s'", num);
        }
    }
    if (line <= 0) {
        return bad(err, 2, bad_idx,
                   "malformed source marker: line numbers start at 1, "
                   "got '%s'", num);
    }
    if (v[3].kind != LANG_TOK_STRING) {
        return bad(err, 3, bad_idx,
                   "malformed source marker: file name must be a quoted "
                   "string, got '%s'", v[3].text);
    }
    /* 尾随字段：任意多个引号串。普通字段是宏名或 `@<轮次>`（ADR-0064
     * D1/D4），拼成一条**显示串**给清单用；`#def` 起的三元组是
     * ADR-0098 的定义处坐标，结构化存进 defs，不进显示串。
     * `in_macro` 单独记：顶层 `%rep` 的链里只有 `@n`，它的列号在源里
     * 有意义，不能像宏体那样丢掉（D4）。 */
    SBuf           chain;
    LangMacroDefs  defs = {0};
    bool           in_macro = false;
    size_t         shown = 0;
    sbuf_init(&chain);
    for (size_t i = 4; i < n; i++) {
        if (v[i].kind != LANG_TOK_STRING) {
            LangSrcMarkStatus st = bad(err, i, bad_idx,
                                       "malformed source marker: macro name "
                                       "must be a quoted string, got '%s'",
                                       v[i].text);
            sbuf_free(&chain);
            free(defs.v);
            return st;
        }
        const char *raw = marker_text(pool, &v[i]);
        if (strcmp(raw, "#def") == 0) {
            if (i + 3 >= n || v[i + 1].kind != LANG_TOK_STRING ||
                v[i + 2].kind != LANG_TOK_STRING ||
                v[i + 3].kind != LANG_TOK_STRING) {
                LangSrcMarkStatus st =
                    bad(err, i, bad_idx,
                        "malformed source marker: #def needs "
                        "\"<macro>\" \"<file>\" \"<line>\"", NULL);
                sbuf_free(&chain);
                free(defs.v);
                return st;
            }
            const char *lns = marker_text(pool, &v[i + 3]);
            long        dl = 0;
            bool        digits = *lns != '\0';
            for (const char *p = lns; *p; p++) {
                if (*p < '0' || *p > '9') {
                    digits = false;
                    break;
                }
                dl = dl * 10 + (*p - '0');
                if (dl > INT_MAX) {
                    digits = false;
                    break;
                }
            }
            if (!digits || dl <= 0) {
                LangSrcMarkStatus st =
                    bad(err, i + 3, bad_idx,
                        "malformed source marker: #def line must be "
                        "decimal and positive, got '%s'", lns);
                sbuf_free(&chain);
                free(defs.v);
                return st;
            }
            in_macro = true;
            if (defs.n < SRC_CHAIN_MAX) {
                if (defs.n == defs.cap) {
                    size_t        ncap = defs.cap ? defs.cap * 2 : 4;
                    LangMacroDef *nd = (LangMacroDef *)realloc(
                        defs.v, ncap * sizeof *nd);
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
        const bool rep = raw[0] == '@';
        if (rep) {
            const char *p = raw + 1;
            if (!*p) {
                LangSrcMarkStatus st = bad(err, i, bad_idx,
                                           "malformed source marker: %%rep "
                                           "iteration must be \"@<n>\" with "
                                           "n >= 1, got '%s'", raw);
                sbuf_free(&chain);
                free(defs.v);
                return st;
            }
            for (; *p; p++) {
                if (*p < '0' || *p > '9') {
                    LangSrcMarkStatus st = bad(err, i, bad_idx,
                                               "malformed source marker: "
                                               "%%rep iteration must be "
                                               "\"@<n>\" with n >= 1, "
                                               "got '%s'", raw);
                    sbuf_free(&chain);
                    free(defs.v);
                    return st;
                }
            }
            if (raw[1] == '0' && raw[2] == '\0') {
                LangSrcMarkStatus st = bad(err, i, bad_idx,
                                           "malformed source marker: %%rep "
                                           "iteration starts at 1, got '%s'",
                                           raw);
                sbuf_free(&chain);
                free(defs.v);
                return st;
            }
        } else {
            in_macro = true;
        }
        if (shown == SRC_CHAIN_MAX) {
            sbuf_puts(&chain, SRC_CHAIN_DOTS);
            break;
        }
        if (shown++) {
            sbuf_puts(&chain, " <- ");
        }
        sbuf_printf(&chain, rep ? "@%s" : "%%%s", raw + (rep ? 1 : 0));
    }
    const char *chain_text =
        chain.len ? lang_pool_intern(pool, chain.data, chain.len) : NULL;
    sbuf_free(&chain);

    if (out) {
        out->pp_line = 0; /* 由调用方填（标记语句自己在中间流里的行号） */
        out->src_line = (int)line;
        out->file = marker_text(pool, &v[3]);
        out->chain = chain_text;
        out->in_macro = in_macro;
        out->defs = defs;
    } else {
        free(defs.v);
    }
    return LANG_SRCMARK_OK;
}
