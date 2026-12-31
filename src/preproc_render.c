/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "preproc_internal.h"

/* preproc_render.c: 记号渲染。 */

/* ================================================================
 * 渲染
 * ================================================================ */

void render_token(const Tok *t, char prefix, bool preserve, SBuf *out) {
    switch (t->kind) {
    case TK_MREF:
        sbuf_putc(out, prefix);
        sbuf_puts(out, t->text);
        break;
    case TK_LITPCT:
        /* "%%" 转义渲染为单个前缀字符；孤立 "%" 原样输出 */
        if (t->text[0] && t->text[1]) {
            sbuf_putc(out, prefix);
        } else {
            sbuf_puts(out, t->text);
        }
        break;
    case TK_PARAM: /* 展开后不应残留；防御性渲染 */
        sbuf_putc(out, prefix);
        sbuf_printf(out, "%d", t->index);
        break;
    case TK_COMMENT:
        /* 行注释：保则原样输出，弃则整段移除 */
        if (t->keep) {
            sbuf_puts(out, t->text);
        }
        break;
    case TK_BCOMMENT:
        if (t->keep) {
            sbuf_puts(out, t->text);
        } else {
            /* 不可保留的块注释：保留内部换行以维持输出行数一致；
             * 归一化模式下无内部换行时输出一个空格，避免两侧记号粘连；
             * 保留模式下原地移除，不额外插入空格 */
            int nl = 0;
            for (const char *s = t->text; *s; s++) {
                if (*s == '\n') {
                    nl++;
                }
            }
            if (nl == 0 && !preserve) {
                sbuf_putc(out, ' ');
            }
            for (int k = 0; k < nl; k++) {
                sbuf_putc(out, '\n');
            }
        }
        break;
    default:
        sbuf_puts(out, t->text);
        break;
    }
}

/* 用 ws 替换记号的前导空白文本（复制所有权） */
void tok_set_ws(Tok *t, const char *ws) {
    char *dup = ws ? str_dup(ws) : NULL;
    free(t->ws);
    t->ws = dup;
}

/* 把 ws 拼到记号现有前导空白文本之前 */
void tok_prepend_ws(Tok *t, const char *ws) {
    if (!ws || !*ws) {
        return;
    }
    if (!t->ws) {
        t->ws = str_dup(ws);
        return;
    }
    size_t a = strlen(ws);
    size_t b = strlen(t->ws);
    char *n = (char *)malloc(a + b + 1);
    if (!n) {
        diag_oom();
    }
    memcpy(n, ws, a);
    memcpy(n + a, t->ws, b + 1);
    free(t->ws);
    t->ws = n;
}

/* 取记号列号；越界或 tv 为空时返回 0（表示列号未知） */
int tv_col(const TokVec *tv, size_t i) { return (tv && i < tv->n) ? tv->v[i].col : 0; }

static void pp_render_mode(const TokVec *tv, char prefix, bool preserve, SBuf *out) {
    for (size_t i = 0; i < tv->n; i++) {
        const Tok *t = &tv->v[i];
        if (t->kind == TK_COMMENT && !t->keep) {
            /* 被丢弃的行注释不留下前置空白（避免行尾空格） */
            continue;
        }
        if (i == 0) {
            /* 行首空白按首记号列号原样保留 */
            if (t->sp_before) {
                if (preserve && t->ws) {
                    sbuf_puts(out, t->ws);
                } else {
                    int n = preserve ? t->sp_count : t->col - 1;
                    if (n < 1) {
                        n = 1;
                    }
                    for (int k = 0; k < n; k++) {
                        sbuf_putc(out, ' ');
                    }
                }
            }
        } else if (t->sp_before) {
            if (preserve && t->ws) {
                sbuf_puts(out, t->ws);
            } else {
                int n = 1;
                if (preserve && t->sp_count > 0) {
                    n = t->sp_count;
                }
                for (int k = 0; k < n; k++) {
                    sbuf_putc(out, ' ');
                }
            }
        }
        render_token(t, prefix, preserve, out);
    }
}

void pp_render(const TokVec *tv, char prefix, SBuf *out) { pp_render_mode(tv, prefix, false, out); }

void pp_render_preserve(const TokVec *tv, char prefix, SBuf *out) {
    pp_render_mode(tv, prefix, true, out);
}
