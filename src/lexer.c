/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "lexer.h"

#include "diag.h"
#include "strutil.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---------------- TokVec ---------------- */

void tv_init(TokVec *tv) {
    tv->v = NULL;
    tv->n = 0;
    tv->cap = 0;
}

void tv_free(TokVec *tv) {
    for (size_t i = 0; i < tv->n; i++) {
        free(tv->v[i].text);
        free(tv->v[i].ws);
    }
    free(tv->v);
    tv->v = NULL;
    tv->n = 0;
    tv->cap = 0;
}

void tv_push(TokVec *tv, Tok t) {
    if (tv->n == tv->cap) {
        size_t ncap = tv->cap ? tv->cap * 2 : 16;
        Tok *nv = (Tok *)realloc(tv->v, ncap * sizeof(Tok));
        if (!nv) {
            diag_oom();
        }
        tv->v = nv;
        tv->cap = ncap;
    }
    tv->v[tv->n++] = t;
}

Tok tok_clone(const Tok *t) {
    Tok c = *t;
    c.text = str_dup(t->text);
    c.ws = t->ws ? str_dup(t->ws) : NULL;
    return c;
}

void tv_clone(TokVec *dst, const TokVec *src) {
    tv_init(dst);
    for (size_t i = 0; i < src->n; i++) {
        tv_push(dst, tok_clone(&src->v[i]));
    }
}

void tv_remove(TokVec *tv, size_t pos, size_t count) {
    if (pos >= tv->n || count == 0) {
        return;
    }
    if (pos + count > tv->n) {
        count = tv->n - pos;
    }
    for (size_t i = pos; i < pos + count; i++) {
        free(tv->v[i].text);
        free(tv->v[i].ws);
    }
    memmove(tv->v + pos, tv->v + pos + count, (tv->n - pos - count) * sizeof(Tok));
    tv->n -= count;
}

void tv_insert(TokVec *tv, size_t pos, TokVec *src) {
    if (src->n == 0) {
        return;
    }
    if (pos > tv->n) {
        pos = tv->n;
    }
    size_t need = tv->n + src->n;
    if (need > tv->cap) {
        size_t ncap = tv->cap ? tv->cap : 16;
        while (ncap < need) {
            ncap *= 2;
        }
        Tok *nv = (Tok *)realloc(tv->v, ncap * sizeof(Tok));
        if (!nv) {
            diag_oom();
        }
        tv->v = nv;
        tv->cap = ncap;
    }
    memmove(tv->v + pos + src->n, tv->v + pos, (tv->n - pos) * sizeof(Tok));
    memcpy(tv->v + pos, src->v, src->n * sizeof(Tok));
    tv->n = need;
    /* src 记号所有权已转移，仅释放数组 */
    free(src->v);
    src->v = NULL;
    src->n = 0;
    src->cap = 0;
}

bool tok_is_comment(const Tok *t) { return t->kind == TK_COMMENT || t->kind == TK_BCOMMENT; }

/* 移除 [pos, pos+count) 并把后续记号前的空白标记补齐 */
static void strip_range(TokVec *tv, size_t pos, size_t count) {
    if (pos + count < tv->n && tv->v[pos + count].sp_before == 0) {
        Tok *nx = &tv->v[pos + count];
        nx->sp_before = 1;
        nx->sp_count = 1;
        free(nx->ws);
        nx->ws = NULL;
    }
    tv_remove(tv, pos, count);
}

void tv_strip_comments(TokVec *tv) {
    size_t i = 0;
    while (i < tv->n) {
        if (tok_is_comment(&tv->v[i])) {
            strip_range(tv, i, 1);
            continue;
        }
        i++;
    }
}

void tv_strip_discarded_comments(TokVec *tv) {
    size_t i = 0;
    while (i < tv->n) {
        if (tok_is_comment(&tv->v[i]) && !tv->v[i].keep) {
            strip_range(tv, i, 1);
            continue;
        }
        i++;
    }
}

size_t tv_first_significant(const TokVec *tv) {
    size_t i = 0;
    while (i < tv->n && tok_is_comment(&tv->v[i])) {
        i++;
    }
    return i;
}

bool tv_has_discarded_comment(const TokVec *tv) {
    for (size_t i = 0; i < tv->n; i++) {
        if (tok_is_comment(&tv->v[i]) && !tv->v[i].keep) {
            return true;
        }
    }
    return false;
}

/* ---------------- 字符分类 ---------------- */

static bool is_digit(int c) { return c >= '0' && c <= '9'; }

static bool is_hexdig(int c) {
    return is_digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

static bool is_id_start(int c) {
    /* ? 与 ~ 不作开头字符：避免与三目/取反运算符歧义（可作内部字符） */
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_' || c == '.' || c == '@' ||
           c == '$' || c == '#';
}

static bool is_id_char(int c) { return is_id_start(c) || is_digit(c) || c == '?' || c == '~'; }

/* 数字字面量后续字符（宽松收集，合法性由表达式层校验） */
static bool is_num_char(int c) {
    return is_digit(c) || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

/* ---------------- 词法分析 ---------------- */

static void push_tok(TokVec *out, TokKind kind, const char *s, size_t n, int line, int col, int sp,
                     const char *ws, size_t wslen, int keep) {
    Tok t;
    t.kind = kind;
    t.text = str_dup_n(s, n);
    t.line = line;
    t.def_line = 0; /* not a macro body: __?LINE?__ falls back to line */
    t.col = col;
    t.sp_before = sp;
    t.sp_count = 0;
    t.ws = wslen ? str_dup_n(ws, wslen) : NULL;
    if (sp) {
        /* 按原列号还原前置空白数量；前记号跨行（块注释）时取其在
         * 最后一行的结束列，否则按同一物理行内的列差计算 */
        int pend = 0;
        if (out->n > 0) {
            const Tok *pt = &out->v[out->n - 1];
            const char *nl = strrchr(pt->text, '\n');
            if (nl) {
                pend = (int)strlen(nl + 1) + 1;
            } else if (pt->line == line) {
                pend = pt->col + (int)strlen(pt->text);
            }
        }
        t.sp_count = pend > 0 && col > pend ? col - pend : (col > 1 ? col - 1 : 1);
    }
    t.index = 0;
    t.keep = keep;
    t.no_expand = false;
    tv_push(out, t);
}

/* 末尾记号文本追加（块注释跨段续接） */
static void tok_text_append(Tok *t, const char *s, size_t n) {
    size_t old = strlen(t->text);
    char *nt = (char *)realloc(t->text, old + n + 1);
    if (!nt) {
        diag_oom();
    }
    memcpy(nt + old, s, n);
    nt[old + n] = '\0';
    t->text = nt;
}

/* 两字符运算符合并表 */
static bool is_two_char_op(const char *p) {
    return (p[0] == '<' && p[1] == '<') || (p[0] == '>' && p[1] == '>') ||
           (p[0] == '<' && p[1] == '=') || (p[0] == '>' && p[1] == '=') ||
           /* `<>` 是「不等」，与 `!=` 同义（NASM 语义） */
           (p[0] == '<' && p[1] == '>') || (p[0] == '=' && p[1] == '=') ||
           (p[0] == '!' && p[1] == '=') || (p[0] == '&' && p[1] == '&') ||
           (p[0] == '|' && p[1] == '|') || (p[0] == '+' && p[1] == '+') ||
           (p[0] == '-' && p[1] == '-');
}

/* 在 p 处按最长匹配选择注释规则；无匹配返回 SIZE_MAX */
static size_t match_comment_rule(const LexRules *rules, const char *p, size_t *len) {
    /* 先只在优先保留性内按最长匹配选择；该优先级无匹配时再放宽到全部规则 */
    for (int pass = 0; pass < 2; pass++) {
        size_t best = (size_t)-1;
        size_t best_len = 0;
        for (size_t i = 0; i < rules->n_comments; i++) {
            const TatumComment *rule = &rules->comments[i];
            const char *s = rule->start;
            size_t l = strlen(s);
            if (l == 0 || l <= best_len) {
                continue;
            }
            if (pass == 0 && (rule->keep ? 1 : 0) != (rules->keep_priority ? 1 : 0)) {
                continue;
            }
            if (strncmp(p, s, l) == 0) {
                best = i;
                best_len = l;
            }
        }
        if (best != (size_t)-1) {
            *len = best_len;
            return best;
        }
    }
    *len = 0;
    return (size_t)-1;
}

/* 块注释内部探测嵌套起始符：只考虑块注释规则，按最长匹配选择。
 * 无匹配返回 SIZE_MAX。 */
static size_t match_block_start(const LexRules *rules, const char *p, size_t *len) {
    size_t best = (size_t)-1;
    size_t best_len = 0;
    for (size_t i = 0; i < rules->n_comments; i++) {
        const TatumComment *rule = &rules->comments[i];
        if (!rule->is_block) {
            continue;
        }
        size_t l = strlen(rule->start);
        if (l == 0 || l <= best_len) {
            continue;
        }
        if (strncmp(p, rule->start, l) == 0) {
            best = i;
            best_len = l;
        }
    }
    *len = best_len;
    return best;
}

bool lexer_feed(LexState *st, const LexRules *rules, const char *file, int line_no,
                const char *text, bool quiet, TokVec *out) {
    const char *p = text;
    const char *line_start = text;
    int ln = line_no;
    int sp = 0;                  /* 当前位置前是否有空白 */
    const char *ws_start = NULL; /* 当前记号前的原始空白文本 */
    size_t ws_len = 0;

    /* 续接上一段未闭合的块注释 */
    if (st->in_block) {
        if (out->n == 0 || out->v[out->n - 1].kind != TK_BCOMMENT ||
            st->rule >= rules->n_comments) {
            st->in_block = false;
            st->depth = 0;
        } else {
            if (st->depth <= 0) {
                st->depth = 1;
                st->stack[0] = st->rule;
            }
            Tok *bt = &out->v[out->n - 1];
            const char *seg = p;
            bool closed = false;
            tok_text_append(bt, "\n", 1);
            while (*p) {
                size_t top = st->stack[st->depth - 1];
                const char *close = rules->comments[top].end;
                size_t elen = strlen(close);
                if (elen > 0 && strncmp(p, close, elen) == 0) {
                    p += elen;
                    st->depth--;
                    if (st->depth == 0) {
                        closed = true;
                        break;
                    }
                    continue;
                }
                if (rules->block_nesting && st->depth < LEX_MAX_NEST) {
                    size_t slen = 0;
                    size_t sri = match_block_start(rules, p, &slen);
                    if (sri != (size_t)-1) {
                        st->stack[st->depth++] = sri;
                        p += slen;
                        continue;
                    }
                }
                p++;
            }
            size_t upto = (size_t)(p - seg);
            tok_text_append(bt, seg, upto);
            for (const char *t = seg; t < seg + upto; t++) {
                if (*t == '\n') {
                    ln++;
                    line_start = t + 1;
                }
            }
            if (!closed) {
                st->in_block = true;
                st->rule = st->stack[0];
                return false;
            }
            st->in_block = false;
            st->depth = 0;
            sp = 1;
        }
    }

    while (*p) {
        char c = *p;
        int col = (int)(p - line_start) + 1;

        /* 换行（仅出现在跨行记录中）：按空白处理并递增行号 */
        if (c == '\n') {
            p++;
            ln++;
            line_start = p;
            sp = 1;
            ws_start = NULL;
            ws_len = 0;
            continue;
        }

        /* 空白：连续的空格/制表符原样记录，供 preserve 渲染使用 */
        if (c == ' ' || c == '\t') {
            if (ws_len == 0) {
                ws_start = p;
            }
            ws_len++;
            p++;
            sp = 1;
            continue;
        }
        if (c == '\r') {
            p++;
            sp = 1;
            continue;
        }

        /* 注释起始符（最长匹配） */
        size_t dlen = 0;
        size_t ri = match_comment_rule(rules, p, &dlen);
        if (ri != (size_t)-1) {
            const TatumComment *rule = &rules->comments[ri];
            if (!rule->is_block) {
                /* 行注释：到本物理行末尾 */
                const char *q = p;
                while (*q && *q != '\n') {
                    q++;
                }
                push_tok(out, TK_COMMENT, p, (size_t)(q - p), ln, col, sp, ws_start, ws_len,
                         rule->keep);
                ws_start = NULL;
                ws_len = 0;
                p = q;
                sp = 1;
                continue;
            }
            /* 块注释：寻找结束符；未找到则停在块注释内部。
             * 启用嵌套时按栈匹配各层起止符，标记只取最外层规则。 */
            const char *q = p + dlen;
            int depth = 1;
            size_t stack[LEX_MAX_NEST];
            stack[0] = ri;
            bool found = false;
            while (*q) {
                size_t top = stack[depth - 1];
                const char *close = rules->comments[top].end;
                size_t elen = strlen(close);
                if (elen > 0 && strncmp(q, close, elen) == 0) {
                    q += elen;
                    depth--;
                    if (depth == 0) {
                        found = true;
                        break;
                    }
                    continue;
                }
                if (rules->block_nesting && depth < LEX_MAX_NEST) {
                    size_t slen = 0;
                    size_t sri = match_block_start(rules, q, &slen);
                    if (sri != (size_t)-1) {
                        stack[depth++] = sri;
                        q += slen;
                        continue;
                    }
                }
                q++;
            }
            if (!found) {
                push_tok(out, TK_BCOMMENT, p, strlen(p), ln, col, sp, ws_start, ws_len, rule->keep);
                ws_start = NULL;
                ws_len = 0;
                st->in_block = true;
                st->depth = depth;
                for (int k = 0; k < depth && k < LEX_MAX_NEST; k++) {
                    st->stack[k] = stack[k];
                }
                st->rule = ri;
                return false;
            }
            push_tok(out, TK_BCOMMENT, p, (size_t)(q - p), ln, col, sp, ws_start, ws_len,
                     rule->keep);
            ws_start = NULL;
            ws_len = 0;
            for (const char *t = p; t < q; t++) {
                if (*t == '\n') {
                    ln++;
                    line_start = t + 1;
                }
            }
            p = q;
            sp = 1;
            continue;
        }

        /* 字符串 / 字符常量（不可跨行） */
        if (c == '\'' || c == '"' || c == '`') {
            char quote = c;
            const char *start = p;
            p++;
            bool closed = false;
            while (*p && *p != '\n') {
                if (quote == '`' && *p == '\\' && p[1] && p[1] != '\n') {
                    p += 2; /* 反引号串支持反斜杠转义对 */
                    continue;
                }
                if (*p == quote) {
                    closed = true;
                    p++;
                    break;
                }
                p++;
            }
            if (!closed) {
                if (quiet) {
                    /* 跳过区：不报错，未闭合串吞到行尾 */
                    push_tok(out, TK_STRING, start, (size_t)(p - start), ln, col, sp, ws_start,
                             ws_len, 0);
                    ws_start = NULL;
                    ws_len = 0;
                    continue;
                }
                diag_error_c_at("LX001", file, ln, col, "unterminated string");
                return false;
            }
            push_tok(out, TK_STRING, start, (size_t)(p - start), ln, col, sp, ws_start, ws_len, 0);
            ws_start = NULL;
            ws_len = 0;
            sp = 0;
            continue;
        }

        /* 指令前缀相关记号 */
        if (c == rules->prefix) {
            char n = p[1];
            if (n == rules->prefix) {
                /* %% 转义：原文保留为 "%%"，渲染时输出单个 % */
                push_tok(out, TK_LITPCT, p, 2, ln, col, sp, ws_start, ws_len, 0);
                ws_start = NULL;
                ws_len = 0;
                p += 2;
            } else if (n == '+') {
                push_tok(out, TK_CONCAT, p, 2, ln, col, sp, ws_start, ws_len, 0);
                ws_start = NULL;
                ws_len = 0;
                p += 2;
            } else if (n == '?') {
                /* %? 宏调用名 / %?? 宏声明名（仅多行宏体内有语义） */
                size_t len = p[2] == '?' ? 2 : 1;
                push_tok(out, TK_MREF, p + 1, len, ln, col, sp, ws_start, ws_len, 0);
                ws_start = NULL;
                ws_len = 0;
                p += 1 + len;
            } else if (is_id_start((unsigned char)n) || is_digit(n)) {
                const char *start = p + 1;
                const char *q = start;
                while (is_id_char((unsigned char)*q)) {
                    q++;
                }
                push_tok(out, TK_MREF, start, (size_t)(q - start), ln, col, sp, ws_start, ws_len,
                         0);
                ws_start = NULL;
                ws_len = 0;
                p = q;
            } else {
                /* 孤立 %（如取模运算符） */
                push_tok(out, TK_LITPCT, p, 1, ln, col, sp, ws_start, ws_len, 0);
                ws_start = NULL;
                ws_len = 0;
                p++;
            }
            sp = 0;
            continue;
        }

        /* $hex 数字字面量 */
        if (c == '$' && is_hexdig((unsigned char)p[1])) {
            const char *start = p;
            p++;
            while (is_num_char((unsigned char)*p)) {
                p++;
            }
            push_tok(out, TK_NUMBER, start, (size_t)(p - start), ln, col, sp, ws_start, ws_len, 0);
            ws_start = NULL;
            ws_len = 0;
            sp = 0;
            continue;
        }

        /* 十进制/前缀数字字面量 */
        if (is_digit(c)) {
            const char *start = p;
            while (is_num_char((unsigned char)*p)) {
                p++;
            }
            push_tok(out, TK_NUMBER, start, (size_t)(p - start), ln, col, sp, ws_start, ws_len, 0);
            ws_start = NULL;
            ws_len = 0;
            sp = 0;
            continue;
        }

        /* 标识符 */
        if (is_id_start((unsigned char)c)) {
            const char *start = p;
            while (is_id_char((unsigned char)*p)) {
                p++;
            }
            push_tok(out, TK_IDENT, start, (size_t)(p - start), ln, col, sp, ws_start, ws_len, 0);
            ws_start = NULL;
            ws_len = 0;
            sp = 0;
            continue;
        }

        /* 两字符运算符 */
        if (is_two_char_op(p)) {
            push_tok(out, TK_PUNCT, p, 2, ln, col, sp, ws_start, ws_len, 0);
            ws_start = NULL;
            ws_len = 0;
            p += 2;
            sp = 0;
            continue;
        }

        /* 单字符标点 */
        push_tok(out, TK_PUNCT, p, 1, ln, col, sp, ws_start, ws_len, 0);
        ws_start = NULL;
        ws_len = 0;
        p++;
        sp = 0;
    }
    return true;
}

bool lex_text(const LexRules *rules, const char *file, int line_no, const char *text, bool quiet,
              TokVec *out, bool *open_block) {
    tv_init(out);
    LexState st;
    memset(&st, 0, sizeof st);
    bool complete = lexer_feed(&st, rules, file, line_no, text, quiet, out);
    if (open_block) {
        *open_block = !complete;
    }
    if (!complete && !quiet) {
        int bcol = 0;
        if (out->n > 0 && out->v[out->n - 1].kind == TK_BCOMMENT) {
            bcol = out->v[out->n - 1].col;
        }
        diag_error_c_at("LX002", file, line_no, bcol, "unterminated block comment");
        return false;
    }
    return complete;
}

size_t lexer_default_comments(TatumComment *out) {
    memset(&out[0], 0, sizeof out[0]);
    out[0].is_block = 0;
    out[0].keep = 1;
    out[0].start[0] = ';';
    out[0].start[1] = '\0';

    memset(&out[1], 0, sizeof out[1]);
    out[1].is_block = 0;
    out[1].keep = 0;
    out[1].start[0] = ';';
    out[1].start[1] = ';';
    out[1].start[2] = '\0';

    memset(&out[2], 0, sizeof out[2]);
    out[2].is_block = 1;
    out[2].keep = 1;
    out[2].start[0] = '/';
    out[2].start[1] = '*';
    out[2].start[2] = '\0';
    out[2].end[0] = '*';
    out[2].end[1] = '/';
    out[2].end[2] = '\0';

    memset(&out[3], 0, sizeof out[3]);
    out[3].is_block = 1;
    out[3].keep = 0;
    out[3].start[0] = '/';
    out[3].start[1] = '*';
    out[3].start[2] = '*';
    out[3].start[3] = '\0';
    out[3].end[0] = '*';
    out[3].end[1] = '*';
    out[3].end[2] = '/';
    out[3].end[3] = '\0';
    return 4;
}

/* ---------------- 兼容入口 ---------------- */

static bool lex_one_line(const char *file, int line_no, const char *text, char prefix, char comment,
                         bool quiet, TokVec *out) {
    TatumComment rule;
    memset(&rule, 0, sizeof rule);
    rule.is_block = 0;
    rule.keep = 1;
    rule.start[0] = comment;
    rule.start[1] = '\0';
    LexRules rules;
    rules.prefix = prefix;
    rules.comments = &rule;
    rules.n_comments = 1;
    rules.keep_priority = true;
    rules.block_nesting = false;

    tv_init(out);
    LexState st;
    memset(&st, 0, sizeof st);
    return lexer_feed(&st, &rules, file, line_no, text, quiet, out);
}

bool lex_line(const char *file, int line_no, const char *text, char prefix, char comment,
              TokVec *out) {
    return lex_one_line(file, line_no, text, prefix, comment, false, out);
}

bool lex_line_quiet(const char *file, int line_no, const char *text, char prefix, char comment,
                    TokVec *out) {
    return lex_one_line(file, line_no, text, prefix, comment, true, out);
}
