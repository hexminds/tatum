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
            fprintf(stderr, "tatum: out of memory\n");
            exit(2);
        }
        tv->v = nv;
        tv->cap = ncap;
    }
    tv->v[tv->n++] = t;
}

Tok tok_clone(const Tok *t) {
    Tok c = *t;
    c.text = str_dup(t->text);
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
    }
    memmove(tv->v + pos, tv->v + pos + count,
            (tv->n - pos - count) * sizeof(Tok));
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
            fprintf(stderr, "tatum: out of memory\n");
            exit(2);
        }
        tv->v = nv;
        tv->cap = ncap;
    }
    memmove(tv->v + pos + src->n, tv->v + pos,
            (tv->n - pos) * sizeof(Tok));
    memcpy(tv->v + pos, src->v, src->n * sizeof(Tok));
    tv->n = need;
    /* src 记号所有权已转移，仅释放数组 */
    free(src->v);
    src->v = NULL;
    src->n = 0;
    src->cap = 0;
}

/* ---------------- 字符分类 ---------------- */

static bool is_digit(int c) { return c >= '0' && c <= '9'; }

static bool is_hexdig(int c) {
    return is_digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

static bool is_id_start(int c) {
    /* ? 与 ~ 不作开头字符：避免与三目/取反运算符歧义（可作内部字符） */
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
           c == '_' || c == '.' || c == '@' || c == '$' || c == '#';
}

static bool is_id_char(int c) {
    return is_id_start(c) || is_digit(c) || c == '?' || c == '~';
}

/* 数字字面量后续字符（宽松收集，合法性由表达式层校验） */
static bool is_num_char(int c) {
    return is_digit(c) || (c >= 'a' && c <= 'z') ||
           (c >= 'A' && c <= 'Z') || c == '_';
}

/* ---------------- 词法分析 ---------------- */

static void push_tok(TokVec *out, TokKind kind, const char *s, size_t n,
                     int line, int col, int sp) {
    Tok t;
    t.kind = kind;
    t.text = str_dup_n(s, n);
    t.line = line;
    t.col = col;
    t.sp_before = sp;
    t.index = 0;
    tv_push(out, t);
}

/* 两字符运算符合并表 */
static bool is_two_char_op(const char *p) {
    return (p[0] == '<' && p[1] == '<') || (p[0] == '>' && p[1] == '>') ||
           (p[0] == '<' && p[1] == '=') || (p[0] == '>' && p[1] == '=') ||
           (p[0] == '=' && p[1] == '=') || (p[0] == '!' && p[1] == '=') ||
           (p[0] == '&' && p[1] == '&') || (p[0] == '|' && p[1] == '|') ||
           (p[0] == '+' && p[1] == '+') || (p[0] == '-' && p[1] == '-');
}

static bool lex_line_ex(const char *file, int line_no, const char *text,
                        char prefix, bool quiet, TokVec *out) {
    tv_init(out);
    const char *p = text;
    int sp = 0; /* 当前位置前是否有空白 */

    while (*p) {
        char c = *p;
        int col = (int)(p - text) + 1;

        /* 空白 */
        if (c == ' ' || c == '\t') {
            p++;
            sp = 1;
            continue;
        }

        /* 注释：; 到行尾 */
        if (c == ';') {
            push_tok(out, TK_COMMENT, p, strlen(p), line_no, col, sp);
            break;
        }

        /* 字符串 / 字符常量 */
        if (c == '\'' || c == '"' || c == '`') {
            char quote = c;
            const char *start = p;
            p++;
            bool closed = false;
            while (*p) {
                if (quote == '`' && *p == '\\' && p[1]) {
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
                    push_tok(out, TK_STRING, start, (size_t)(p - start),
                             line_no, col, sp);
                    break;
                }
                diag_error(file, line_no, "unterminated string");
                return false;
            }
            push_tok(out, TK_STRING, start, (size_t)(p - start),
                     line_no, col, sp);
            sp = 0;
            continue;
        }

        /* 指令前缀相关记号 */
        if (c == prefix) {
            char n = p[1];
            if (n == prefix) {
                /* %% 转义：原文保留为 "%%"，渲染时输出单个 % */
                push_tok(out, TK_LITPCT, p, 2, line_no, col, sp);
                p += 2;
            } else if (n == '+') {
                push_tok(out, TK_CONCAT, p, 2, line_no, col, sp);
                p += 2;
            } else if (n == '?') {
                /* %? 宏调用名 / %?? 宏声明名（仅多行宏体内有语义） */
                size_t len = p[2] == '?' ? 2 : 1;
                push_tok(out, TK_MREF, p + 1, len, line_no, col, sp);
                p += 1 + len;
            } else if (is_id_start((unsigned char)n) || is_digit(n)) {
                const char *start = p + 1;
                const char *q = start;
                while (is_id_char((unsigned char)*q)) {
                    q++;
                }
                push_tok(out, TK_MREF, start, (size_t)(q - start),
                         line_no, col, sp);
                p = q;
            } else {
                /* 孤立 %（如取模运算符） */
                push_tok(out, TK_LITPCT, p, 1, line_no, col, sp);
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
            push_tok(out, TK_NUMBER, start, (size_t)(p - start),
                     line_no, col, sp);
            sp = 0;
            continue;
        }

        /* 十进制/前缀数字字面量 */
        if (is_digit(c)) {
            const char *start = p;
            while (is_num_char((unsigned char)*p)) {
                p++;
            }
            push_tok(out, TK_NUMBER, start, (size_t)(p - start),
                     line_no, col, sp);
            sp = 0;
            continue;
        }

        /* 标识符 */
        if (is_id_start((unsigned char)c)) {
            const char *start = p;
            while (is_id_char((unsigned char)*p)) {
                p++;
            }
            push_tok(out, TK_IDENT, start, (size_t)(p - start),
                     line_no, col, sp);
            sp = 0;
            continue;
        }

        /* 两字符运算符 */
        if (is_two_char_op(p)) {
            push_tok(out, TK_PUNCT, p, 2, line_no, col, sp);
            p += 2;
            sp = 0;
            continue;
        }

        /* 单字符标点 */
        push_tok(out, TK_PUNCT, p, 1, line_no, col, sp);
        p++;
        sp = 0;
    }
    return true;
}

bool lex_line(const char *file, int line_no, const char *text,
              char prefix, TokVec *out) {
    return lex_line_ex(file, line_no, text, prefix, false, out);
}

bool lex_line_quiet(const char *file, int line_no, const char *text,
                    char prefix, TokVec *out) {
    return lex_line_ex(file, line_no, text, prefix, true, out);
}
