#include "lang_ir.h"

#include "diag.h"
#include "lang_ast.h"

#include <stdlib.h>

void lang_ir_init(LangIr *ir) {
    ir->v = NULL;
    ir->n = 0;
    ir->cap = 0;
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
