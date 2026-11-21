#include "lang_ir.h"

#include "diag.h"
#include "lang_ast.h"

#include <stdlib.h>

void lang_ir_init(LangIr *ir) {
    ir->v = NULL;
    ir->n = 0;
    ir->cap = 0;
    ir->srcmap.v = NULL;
    ir->srcmap.n = 0;
    ir->srcmap.cap = 0;
}

void lang_srcmap_push(LangSrcMap *m, int pp_line, int src_line,
                      const char *file, const char *chain, bool in_macro) {
    if (m->n == m->cap) {
        size_t       ncap = m->cap ? m->cap * 2 : 16;
        LangSrcMark *nv = (LangSrcMark *)realloc(m->v, ncap * sizeof *nv);
        if (!nv) {
            diag_oom();
        }
        m->v = nv;
        m->cap = ncap;
    }
    m->v[m->n].pp_line = pp_line;
    m->v[m->n].src_line = src_line;
    m->v[m->n].file = file;
    m->v[m->n].chain = chain;
    m->v[m->n].in_macro = in_macro;
    m->n++;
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
    free(ir->srcmap.v); /* 标记文本借用池，只释放数组 */
    ir->srcmap.v = NULL;
    ir->srcmap.n = 0;
    ir->srcmap.cap = 0;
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
