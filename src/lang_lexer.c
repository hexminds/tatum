/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "lang_lexer.h"

#include "diag.h"
#include "strutil.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    const char *p;          /* 当前字符 */
    const char *line_start; /* 当前行首字符 */
    int line;               /* 当前行号，从 1 开始 */
    int depth;              /* () 与 [] 的嵌套深度 */
    bool nasm;              /* 按 NASM 方言扫描（ADR-0074 D2） */
    bool asm86;             /* 按 ASM86 方言扫描（ADR-0162） */
    bool masm;              /* 按 MASM 方言扫描（ADR-0217） */
    bool quiet;             /* 静默试扫：不报 LX…（ADR-0097 D1） */
    const char *file;
    LangPool *pool;   /* 记号文本驻留于此（ADR-0037） */
    LangDocVec *docs; /* ADR-0253 D2：文档注释侧通道，可为 NULL */
} Lexer;

/* ---------------- 记号向量 ---------------- */

void lang_docvec_init(LangDocVec *docs) {
    docs->v = NULL;
    docs->n = 0;
    docs->cap = 0;
}

void lang_docvec_free(LangDocVec *docs) {
    /* text 借用驻留池，这里只释放数组 */
    free(docs->v);
    docs->v = NULL;
    docs->n = 0;
    docs->cap = 0;
}

static void push_doc(Lexer *lx, int line, int col, int end_line, int end_col, int is_block,
                     const char *s, size_t n) {
    LangDoc d;
    if (!lx->docs) {
        return;
    }
    d.line = line;
    d.col = col;
    d.end_line = end_line;
    d.end_col = end_col;
    d.is_block = is_block;
    d.text = lang_pool_intern(lx->pool, s, n);
    if (lx->docs->n == lx->docs->cap) {
        size_t ncap = lx->docs->cap ? lx->docs->cap * 2 : 8;
        LangDoc *nv = (LangDoc *)realloc(lx->docs->v, ncap * sizeof(LangDoc));
        if (!nv) {
            diag_oom();
        }
        lx->docs->v = nv;
        lx->docs->cap = ncap;
    }
    lx->docs->v[lx->docs->n++] = d;
}

void lang_tokvec_init(LangTokVec *tv) {
    tv->v = NULL;
    tv->n = 0;
    tv->cap = 0;
    tv->masm = 0;
}

void lang_tokvec_free(LangTokVec *tv) {
    /* 记号文本借用驻留池（ADR-0037），这里只释放记号数组 */
    free(tv->v);
    tv->v = NULL;
    tv->n = 0;
    tv->cap = 0;
}

static void lang_tokvec_push(LangTokVec *tv, LangTok t) {
    if (tv->n == tv->cap) {
        size_t ncap = tv->cap ? tv->cap * 2 : 16;
        LangTok *nv = (LangTok *)realloc(tv->v, ncap * sizeof(LangTok));
        if (!nv) {
            diag_oom();
        }
        tv->v = nv;
        tv->cap = ncap;
    }
    tv->v[tv->n++] = t;
}

static void push_tok(Lexer *lx, LangTokVec *out, LangTokKind kind, const char *s, size_t n,
                     int line, int col) {
    LangTok t;
    t.kind = kind;
    t.text = lang_pool_intern(lx->pool, s, n); /* 借用池，不复制到堆 */
    t.line = line;
    t.col = col;
    lang_tokvec_push(out, t);
}

void lang_lex_options_init(LangLexOptions *opt) {
    opt->meta_prefix = '#';
    opt->meta_enabled = true;
    opt->nasm = false;
    opt->asm86 = false;
    opt->masm = false;
    opt->quiet = false;
    opt->docs = NULL;
}

/* ---------------- 字符分类 ---------------- */

static bool is_digit(int c) { return c >= '0' && c <= '9'; }

static bool is_hexdig(int c) {
    return is_digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

static bool is_bindig(int c) { return c == '0' || c == '1'; }

static bool is_octdig(int c) { return c >= '0' && c <= '7'; }

static bool is_id_start(int c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_';
}

static bool is_id_char(int c) { return is_id_start(c) || is_digit(c); }

/* NASM 的标识符字符集（include/nctype.h + nasmlib/nctype.c）：
 *   IDSTART = 字母、'_'、'.'、'@'、'?'，以及无 ctype 的非 ASCII 字节；
 *   ID      = 上面的集合 + 数字 + '$'、'#'、'~'。
 * 这里**故意不把 '.' 当首字符**：单个 `.name` 仍按「`.` + 标识符」两个记号
 * 产出，交给汇编器的局部引用合并（`merge_local_refs`）——那条路径已经支持
 * 归属基与 `..@N.name`。以 `..` 开头的标识符由 scan_source 单独整体扫描
 * （`..start`、pp 产出的 `..@6.bs`）。 */
static bool is_nasm_id_start(int c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_' || c == '@' || c == '?' ||
           (unsigned char)c >= 0x80;
}

static bool is_nasm_id_char(int c) {
    return is_nasm_id_start(c) || is_digit(c) || c == '.' || c == '$' || c == '#' || c == '~';
}

/* MASM 标识符：普通标识符加 `@`（`@data`、`@code`、`@@` 局部标号）。
 * 不把 `?` 当起始字符，避免与未初始化数据的 `?` 冲突（ADR-0218）。 */
static bool is_masm_id_start(int c) { return is_id_start(c) || c == '@'; }

static bool is_masm_id_char(int c) { return is_id_char(c) || c == '@'; }

/* NASM 的进制字母（include/nasmlib.h:radix_letter）。 */
static int nasm_radix_letter(char c) {
    switch (c) {
    case 'b':
    case 'B':
    case 'y':
    case 'Y':
        return 2;
    case 'o':
    case 'O':
    case 'q':
    case 'Q':
        return 8;
    case 'h':
    case 'H':
    case 'x':
    case 'X':
        return 16;
    case 'd':
    case 'D':
    case 't':
    case 'T':
        return 10;
    default:
        return 0;
    }
}

bool lang_parse_int_nasm(const char *text, int64_t *out) {
    if (!text || !*text || *text == '-') {
        return false;
    }
    const char *r = text;
    const char *q = text + strlen(text);
    int len = (int)(q - r);
    int pradix = 0, sradix = 0, radix;
    size_t plen = 0, slen = 0;

    if (len > 2 && r[0] == '0' && (pradix = nasm_radix_letter(r[1])) != 0) {
        plen = 2;
    } else if (len > 1 && r[0] == '$') {
        pradix = 16;
        plen = 1;
    }
    if (len > 1 && (sradix = nasm_radix_letter(q[-1])) != 0) {
        slen = 1;
    }
    /* 前缀与后缀同时出现时取较大基数（NASM readnum 的原判据）。 */
    if (pradix > sradix) {
        radix = pradix;
        r += plen;
    } else if (sradix > pradix) {
        radix = sradix;
        q -= slen;
    } else {
        radix = 10;
    }
    if (r >= q) {
        return false;
    }

    uint64_t v = 0;
    for (const char *p = r; p < q; p++) {
        char c = *p;
        int d;
        if (c == '_') {
            continue; /* NASM 允许任意位置的 '_' 分隔符 */
        }
        if (c >= '0' && c <= '9') {
            d = c - '0';
        } else if (c >= 'a' && c <= 'f') {
            d = c - 'a' + 10;
        } else if (c >= 'A' && c <= 'F') {
            d = c - 'A' + 10;
        } else {
            return false;
        }
        if (d >= radix) {
            return false;
        }
        if (v > (UINT64_MAX - (uint64_t)d) / (uint64_t)radix) {
            return false;
        }
        v = v * (uint64_t)radix + (uint64_t)d;
    }
    *out = (int64_t)v;
    return true;
}

/* 单字符标点与运算符 */
static bool is_punct(int c) {
    switch (c) {
    case '+':
    case '-':
    case '*':
    case '/':
    case '%':
    case '&':
    case '|':
    case '^':
    case '~':
    case '!':
    case '<':
    case '>':
    case '=':
    case '?':
    case ':':
    case ',':
    case '.':
    case '{':
    case '}':
    case '(':
    case ')':
    case '[':
    case ']':
    case '$':
        return true;
    default:
        return false;
    }
}

/* 两字符运算符（含区间运算符 ..），全部为定长 2 */
static bool match_two_char(const char *p, size_t *len) {
    switch (p[0]) {
    case '.':
        if (p[1] == '.') {
            *len = 2;
            return true;
        }
        break;
    case ':':
        if (p[1] == ':') {
            *len = 2;
            return true;
        }
        break;
    case '<':
        if (p[1] == '<' || p[1] == '=' || p[1] == '>') {
            *len = 2;
            return true;
        }
        break;
    case '>':
        if (p[1] == '>' || p[1] == '=') {
            *len = 2;
            return true;
        }
        break;
    case '=':
        if (p[1] == '=') {
            *len = 2;
            return true;
        }
        break;
    case '!':
        if (p[1] == '=') {
            *len = 2;
            return true;
        }
        break;
    case '&':
        if (p[1] == '&') {
            *len = 2;
            return true;
        }
        break;
    case '|':
        if (p[1] == '|') {
            *len = 2;
            return true;
        }
        break;
    default:
        break;
    }
    *len = 0;
    return false;
}

/* ---------------- 词法扫描 ---------------- */

/* 换行后的行号与行首更新；CRLF 与孤立 CR 都按一个换行处理 */
static const char *advance_newline(Lexer *lx, const char *p) {
    if (*p == '\r' && p[1] == '\n') {
        p += 2;
    } else {
        p += 1;
    }
    lx->line++;
    lx->line_start = p;
    return p;
}

static bool scan_ident(Lexer *lx, LangTokVec *out) {
    const char *s = lx->p;
    int line = lx->line;
    int col = (int)(lx->p - lx->line_start) + 1;
    /* `..@N.name` 是预处理器产出的全局局部标号，tatum 方言也要整体吞掉；
     * 否则这里以零长度返回、外层指针不动，会原地死循环。 */
    bool nasm_chars = lx->nasm || (s[0] == '.' && s[1] == '.');
    const char *p = lx->p;

    /* MASM 处理器/简化段伪指令的引导点（`.386`、`.MODEL`、`.DATA?`）：
     * 点本身不是标识符字符，先吞掉再从后续字符继续扫描，避免零长度记号
     * 原地打转；`.` 不吃进标识符正文，`.DATA?` 的 `?` 另作标点记号。 */
    if (lx->masm && !nasm_chars && *p == '.') {
        p++;
    }
    while (nasm_chars
               ? is_nasm_id_char((unsigned char)*p)
               : (lx->masm ? is_masm_id_char((unsigned char)*p) : is_id_char((unsigned char)*p))) {
        p++;
    }
    lx->p = p;
    push_tok(lx, out, LANG_TOK_IDENT, s, (size_t)(lx->p - s), line, col);
    return true;
}

/* NASM 的数字/浮点扫描（asm/stdscan.c 的循环照搬）：'h'/'x' 切十六进制、
 * 'e'/'p' 带符号切浮点、其余字母数字与 '_' 一律吃进，'.' 标记浮点。
 * 合法性（进制与数位）留给 lang_parse_int_nasm，与本文件其余数字一致：
 * 词法只负责切出记号原文。 */
static bool scan_number_nasm(Lexer *lx, LangTokVec *out) {
    const char *s = lx->p;
    int line = lx->line;
    int col = (int)(lx->p - lx->line_start) + 1;
    const char *q = lx->p;
    bool is_hex = false;
    bool has_e = false;
    bool is_float = false;

    if (*q == '$') {
        q++;
        is_hex = true;
    }
    for (;;) {
        char c = *q;
        if (c == '\0' || c == '\n' || c == '\r') {
            break;
        }
        if (!is_hex && (c == 'e' || c == 'E')) {
            has_e = true;
            if (q[1] == '+' || q[1] == '-') {
                is_float = true;
                q += 2;
            } else {
                q++;
            }
            continue;
        }
        if (c == 'h' || c == 'H' || c == 'x' || c == 'X') {
            is_hex = true;
            q++;
            continue;
        }
        if (c == 'p' || c == 'P') {
            is_float = true;
            q++;
            if (*q == '+' || *q == '-') {
                q++;
            }
            continue;
        }
        if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            c == '_' || c == '$') {
            q++;
            continue;
        }
        if (c == '.') {
            is_float = true;
            q++;
            continue;
        }
        break;
    }
    if (has_e && !is_hex) {
        is_float = true;
    }
    lx->p = q;
    push_tok(lx, out, is_float ? LANG_TOK_FLOAT : LANG_TOK_NUMBER, s, (size_t)(q - s), line, col);
    return true;
}

/* MASM 数字：整数按 H/Q/B/D/T/O 后缀校验（lang_parse_int_asm86）；
 * 带小数点的字面量（可再接指数）产出 LANG_TOK_FLOAT（ADR-0231 B4）。
 * 指数仅在已有小数点时识别，避免把 `0E5H` 这类十六进制整数误判为
 * 浮点。非法时按既有恢复策略产出 0 值记号，避免次生诊断。 */
static bool scan_number_asm86(Lexer *lx, LangTokVec *out) {
    const char *s = lx->p;
    int line = lx->line;
    int col = (int)(lx->p - lx->line_start) + 1;
    const char *p = lx->p;
    bool is_float = false;

    while (is_digit((unsigned char)*p)) {
        p++;
    }
    if (*p == '.' && is_digit((unsigned char)p[1])) {
        is_float = true;
        p++;
        while (is_digit((unsigned char)*p)) {
            p++;
        }
    }
    if (is_float && (*p == 'e' || *p == 'E')) {
        const char *q = p + 1;
        if (*q == '+' || *q == '-') {
            q++;
        }
        if (is_digit((unsigned char)*q)) {
            p = q;
            while (is_digit((unsigned char)*p)) {
                p++;
            }
        }
    }
    if (is_float) {
        /* 数字后紧跟标识符字符：非法后缀（如 1.5x）。 */
        if (is_id_char((unsigned char)*p)) {
            if (!lx->quiet) {
                diag_error_c_at("LX003", lx->file, line, col, "invalid numeric literal");
            }
            while (is_id_char((unsigned char)*p)) {
                p++;
            }
            lx->p = p;
            push_tok(lx, out, LANG_TOK_NUMBER, "0", 1, line, col);
            return true;
        }
        lx->p = p;
        push_tok(lx, out, LANG_TOK_FLOAT, s, (size_t)(p - s), line, col);
        return true;
    }

    /* 整数：从首位数字起吃掉连续的字母数字，再按后缀校验。 */
    int64_t v = 0;
    char buf[128];
    size_t n;

    while (is_id_char((unsigned char)*p)) {
        p++;
    }
    n = (size_t)(p - s);
    if (n == 0 || n >= sizeof buf) {
        if (!lx->quiet) {
            diag_error_c_at("LX003", lx->file, line, col, "invalid numeric literal");
        }
        lx->p = p;
        push_tok(lx, out, LANG_TOK_NUMBER, "0", 1, line, col);
        return true;
    }
    memcpy(buf, s, n);
    buf[n] = '\0';
    if (!lang_parse_int_asm86(buf, &v)) {
        if (!lx->quiet) {
            diag_error_c_at("LX003", lx->file, line, col, "invalid numeric literal");
        }
        lx->p = p;
        push_tok(lx, out, LANG_TOK_NUMBER, "0", 1, line, col);
        return true;
    }
    lx->p = p;
    push_tok(lx, out, LANG_TOK_NUMBER, s, (size_t)(p - s), line, col);
    return true;
}

/* `$TITLE(text)`：整行标题伪指令，接受并忽略（ADR-0162 D1）。返回 true
 * 表示已识别并吞到行尾；不是 `$TITLE` 时返回 false 且不移动指针。 */
static bool scan_asm86_title(Lexer *lx) {
    static const char title[] = "$TITLE";
    const char *p = lx->p;

    for (size_t i = 0; title[i]; i++) {
        char c = p[i];
        if (c >= 'a' && c <= 'z') {
            c = (char)(c - 'a' + 'A');
        }
        if (c != title[i]) {
            return false;
        }
    }
    p += sizeof title - 1;
    while (*p == ' ' || *p == '\t') {
        p++;
    }
    if (*p != '(') {
        return false;
    }
    while (*p && *p != '\n' && *p != '\r') {
        p++;
    }
    lx->p = p;
    return true;
}

static bool scan_number(Lexer *lx, LangTokVec *out) {
    const char *s = lx->p;
    int line = lx->line;
    int col = (int)(lx->p - lx->line_start) + 1;
    const char *p = lx->p;
    bool is_float = false;

    if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
        p += 2;
        if (!is_hexdig((unsigned char)*p)) {
            /* 恢复（ADR-0039 D2）：跳过整段非法后缀、产出 0 值记号，
             * 避免后续解析再把它当作标识符报第二条错。 */
            if (!lx->quiet) {
                diag_error_c_at("LX003", lx->file, line, col, "invalid numeric literal");
            }
            while (is_id_char((unsigned char)*p)) {
                p++;
            }
            lx->p = p;
            push_tok(lx, out, LANG_TOK_NUMBER, "0", 1, line, col);
            return true;
        }
        while (is_hexdig((unsigned char)*p)) {
            p++;
        }
    } else if (p[0] == '0' && (p[1] == 'b' || p[1] == 'B')) {
        p += 2;
        if (!is_bindig((unsigned char)*p)) {
            /* 恢复（ADR-0039 D2）：跳过整段非法后缀、产出 0 值记号，
             * 避免后续解析再把它当作标识符报第二条错。 */
            if (!lx->quiet) {
                diag_error_c_at("LX003", lx->file, line, col, "invalid numeric literal");
            }
            while (is_id_char((unsigned char)*p)) {
                p++;
            }
            lx->p = p;
            push_tok(lx, out, LANG_TOK_NUMBER, "0", 1, line, col);
            return true;
        }
        while (is_bindig((unsigned char)*p)) {
            p++;
        }
    } else if (p[0] == '0' && (p[1] == 'o' || p[1] == 'O')) {
        p += 2;
        if (!is_octdig((unsigned char)*p)) {
            /* 恢复（ADR-0039 D2）：跳过整段非法后缀、产出 0 值记号，
             * 避免后续解析再把它当作标识符报第二条错。 */
            if (!lx->quiet) {
                diag_error_c_at("LX003", lx->file, line, col, "invalid numeric literal");
            }
            while (is_id_char((unsigned char)*p)) {
                p++;
            }
            lx->p = p;
            push_tok(lx, out, LANG_TOK_NUMBER, "0", 1, line, col);
            return true;
        }
        while (is_octdig((unsigned char)*p)) {
            p++;
        }
    } else {
        while (is_digit((unsigned char)*p)) {
            p++;
        }
        /* {1toN} 广播装饰符：1to16 等按整体数字记号处理，由操作数
         * 解析器识别；出现在普通表达式中的 1toN 在求值时另行报错。 */
        if ((*p == 't' || *p == 'T') && (p[1] == 'o' || p[1] == 'O') &&
            is_digit((unsigned char)p[2])) {
            p += 2;
            while (is_digit((unsigned char)*p)) {
                p++;
            }
        }
        if (*p == '.' && is_digit((unsigned char)p[1])) {
            is_float = true;
            p++;
            while (is_digit((unsigned char)*p)) {
                p++;
            }
        }
        if (*p == 'e' || *p == 'E') {
            const char *q = p + 1;
            if (*q == '+' || *q == '-') {
                q++;
            }
            if (is_digit((unsigned char)*q)) {
                is_float = true;
                p = q;
                while (is_digit((unsigned char)*p)) {
                    p++;
                }
            }
        }
    }

    /* 数字后紧跟标识符字符：非法后缀（如 12ab、0x1G、1_000、1.5e） */
    if (is_id_char((unsigned char)*p)) {
        if (!lx->quiet) {
            diag_error_c_at("LX003", lx->file, line, col, "invalid numeric literal");
        }
        while (is_id_char((unsigned char)*p)) {
            p++;
        }
        lx->p = p;
        push_tok(lx, out, LANG_TOK_NUMBER, "0", 1, line, col);
        return true;
    }

    lx->p = p;
    push_tok(lx, out, is_float ? LANG_TOK_FLOAT : LANG_TOK_NUMBER, s, (size_t)(p - s), line, col);
    return true;
}

static bool scan_string(Lexer *lx, LangTokVec *out) {
    const char *s = lx->p;
    int line = lx->line;
    int col = (int)(lx->p - lx->line_start) + 1;
    const char quote = *lx->p;
    const bool esc = (quote == '`');
    const char *p = lx->p + 1;

    while (*p) {
        /* 只有反引号串里反斜杠才吃掉下一个字符（ADR-0069 D1）。单/双引号
         * 不解转义，`'\n'` 在三字符处就结束；也没有双写逃逸。 */
        if (esc && *p == '\\') {
            if (p[1] == '\0' || p[1] == '\n' || p[1] == '\r') {
                break;
            }
            p += 2;
            continue;
        }
        if (*p == quote) {
            p++;
            lx->p = p;
            push_tok(lx, out, LANG_TOK_STRING, s, (size_t)(p - s), line, col);
            return true;
        }
        if (*p == '\n' || *p == '\r') {
            break;
        }
        p++;
    }

    /* 恢复（ADR-0039 D2）：截断到行尾，产出一个空串记号继续。
     * 必须真的推到行尾：尾部反斜杠转义（`"a\`）会让上面的循环停在 `\` 上，
     * 只把 lx->p 留在原地就会再报一条 `unexpected character '\'`——一次笔误
     * 报两条，违反 D3 的「不产生次生诊断」。 */
    if (!lx->quiet) {
        diag_error_c_at("LX001", lx->file, line, col, "unterminated string literal");
    }
    while (*p && *p != '\n' && *p != '\r') {
        p++;
    }
    lx->p = p;
    push_tok(lx, out, LANG_TOK_STRING, "\"\"", 2, line, col);
    return true;
}

static bool scan_line_comment(Lexer *lx, size_t skip) {
    const char *p = lx->p + skip;

    while (*p && *p != '\n' && *p != '\r') {
        p++;
    }
    lx->p = p;
    return true;
}

static bool scan_block_comment(Lexer *lx) {
    int line = lx->line;
    int col = (int)(lx->p - lx->line_start) + 1;
    const char *p = lx->p + 2;

    while (*p) {
        if (p[0] == '*' && p[1] == '/') {
            lx->p = p + 2;
            return true;
        }
        if (*p == '\n' || *p == '\r') {
            p = advance_newline(lx, p);
            continue;
        }
        p++;
    }

    /* 恢复（ADR-0039 D2）：吞到文件末尾，词法在此结束。 */
    if (!lx->quiet) {
        diag_error_c_at("LX002", lx->file, line, col, "unterminated block comment");
    }
    lx->p = p;
    return true;
}

/* ADR-0253 D2：`///` 行文档注释。内容取前导三斜杠之后到行尾，
 * 消费范围与普通 `//` 相同，因此记号流完全一致。 */
static bool scan_doc_line(Lexer *lx) {
    const int line = lx->line;
    const int col = (int)(lx->p - lx->line_start) + 1;
    const char *start = lx->p + 3;
    const char *p = start;

    while (*p && *p != '\n' && *p != '\r') {
        p++;
    }
    push_doc(lx, line, col, line, (int)(p - lx->line_start) + 1, 0, start, (size_t)(p - start));
    lx->p = p;
    return true;
}

/* ADR-0253 D2: block documentation comment starting with slash-star-star.
 * It closes at the first star-slash pair; trailing extra stars are stripped so
 * the preproc-style double-star closing form is also accepted. Unterminated
 * input reports LX002 and is swallowed to EOF, like ordinary block comments. */
static bool scan_doc_block(Lexer *lx) {
    const int line = lx->line;
    const int col = (int)(lx->p - lx->line_start) + 1;
    const char *start = lx->p + 3;
    const char *p = start;

    while (*p) {
        if (p[0] == '*' && p[1] == '/') {
            break;
        }
        if (*p == '\n' || *p == '\r') {
            p = advance_newline(lx, p);
        } else {
            p++;
        }
    }
    if (!*p && !lx->quiet) {
        diag_error_c_at("LX002", lx->file, line, col, "unterminated block comment");
    }
    const char *end_text = p;
    while (end_text > start && end_text[-1] == '*') {
        end_text--;
    }
    push_doc(lx, line, col, lx->line, (int)(p - lx->line_start) + 1, 1, start,
             (size_t)(end_text - start));
    lx->p = *p ? p + 2 : p;
    return true;
}

/* 大小写不敏感地比较一个小写单词（MASM `COMMENT`）。 */
static bool masm_word_ci(const char *p, const char *w) {
    for (; *w; p++, w++) {
        unsigned char c = (unsigned char)*p;
        if (c >= 'A' && c <= 'Z') {
            c = (unsigned char)(c - 'A' + 'a');
        }
        if (c != (unsigned char)*w) {
            return false;
        }
    }
    return true;
}

/* MASM `COMMENT <分隔符>`：从本行起吞到再次以该字符开头的行。
 * 只在逻辑行首（允许前导空白）识别，避免把标识符 COMMENT 当伪指令。 */
static bool scan_masm_comment(Lexer *lx) {
    for (const char *q = lx->line_start; q < lx->p; q++) {
        if (*q != ' ' && *q != '\t') {
            return false;
        }
    }
    if (!masm_word_ci(lx->p, "comment")) {
        return false;
    }
    const int eline = lx->line;
    const int ecol = (int)(lx->p - lx->line_start) + 1;
    const char *p = lx->p + 7;
    if (*p && *p != ' ' && *p != '\t' && *p != '\n' && *p != '\r') {
        return false;
    }
    while (*p == ' ' || *p == '\t') {
        p++;
    }
    if (!*p || *p == '\n' || *p == '\r') {
        return false; /* 没有分隔符：留给普通标识符路径报错 */
    }
    const char delim = *p++;
    for (;;) {
        while (*p && *p != delim) {
            if (*p == '\n' || *p == '\r') {
                p = advance_newline(lx, p);
            } else {
                p++;
            }
        }
        if (*p == delim) {
            p++;
            while (*p && *p != '\n' && *p != '\r') {
                p++; /* 结束分隔符后的剩余内容忽略 */
            }
            break;
        }
        lx->p = p;
        if (!lx->quiet) {
            diag_error_c_at("LX002", lx->file, eline, ecol, "unterminated block comment");
        }
        return true;
    }
    lx->p = p;
    return true;
}

static bool scan_source(const LangLexOptions *opt, LangPool *pool, LangTokVec *out,
                        const char *file, const char *text) {
    Lexer lx;
    lx.p = text;
    lx.line_start = text;
    lx.line = 1;
    lx.depth = 0;
    lx.nasm = opt->nasm;
    lx.asm86 = opt->asm86;
    lx.masm = opt->masm;
    lx.quiet = opt->quiet;
    lx.file = file;
    lx.pool = pool;
    lx.docs = opt->docs;

    /* 跳过 UTF-8 BOM，避免把 BOM 当作非法字符 */
    if ((unsigned char)lx.p[0] == 0xEF && (unsigned char)lx.p[1] == 0xBB &&
        (unsigned char)lx.p[2] == 0xBF) {
        lx.p += 3;
        lx.line_start = lx.p;
    }

    while (*lx.p) {
        const char c = *lx.p;
        const int line = lx.line;
        const int col = (int)(lx.p - lx.line_start) + 1;

        if (c == '\n' || c == '\r') {
            if (lx.depth == 0) {
                push_tok(&lx, out, LANG_TOK_NEWLINE, "\n", 1, line, col);
            }
            lx.p = advance_newline(&lx, lx.p);
            continue;
        }

        if (c == ' ' || c == '\t') {
            lx.p++;
            continue;
        }

        /* ADR-0253 D1/D2: doc comments are recognised before ordinary ones. */
        if (c == '/' && lx.p[1] == '/' && lx.p[2] == '/') {
            if (!scan_doc_line(&lx)) {
                return false;
            }
            continue;
        }
        if (c == '/' && lx.p[1] == '*' && lx.p[2] == '*' && lx.p[3] != '/') {
            if (!scan_doc_block(&lx)) {
                return false;
            }
            continue;
        }
        if (c == '/' && lx.p[1] == '/') {
            if (!scan_line_comment(&lx, 2)) {
                return false;
            }
            continue;
        }
        if (c == '/' && lx.p[1] == '*') {
            if (!scan_block_comment(&lx)) {
                return false;
            }
            continue;
        }

        /* NASM / MASM 方言：`;` 是行注释（asm/stdscan.c 遇 ';' 直接返回
         * EOS；MASM 同义）。tatum 方言里 `;` 仍是同行语句分隔符。 */
        if ((lx.nasm || lx.asm86) && c == ';') {
            if (!scan_line_comment(&lx, 1)) {
                return false;
            }
            continue;
        }

        /* MASM 的 `$TITLE(text)`：整行标题伪指令，不产生记号与字节。 */
        if (lx.asm86 && c == '$' && scan_asm86_title(&lx)) {
            continue;
        }

        /* MASM 的 `COMMENT <分隔符>` 块注释（ADR-0217 D3）：只在行首
         * （允许前导空白）识别，吞到再次以该字符开头的行。 */
        if (lx.masm && scan_masm_comment(&lx)) {
            continue;
        }

        /* MASM 处理器伪指令 `.386` 等：让 `.` 后接字母/数字整体成为标识符，
         * 由汇编层决定是切位宽还是报 AS282。但成员访问 `base.field` 的 `.`
         * 紧跟在标识符字符之后，必须仍切成独立的点号记号（否则 `Point.y`
         * 会被当成单个 `.y` 标识符，PA006）。 */
        if (lx.masm && c == '.' &&
            (is_id_start((unsigned char)lx.p[1]) || is_digit((unsigned char)lx.p[1])) &&
            (lx.p == lx.line_start || !is_masm_id_char((unsigned char)lx.p[-1]))) {
            if (!scan_ident(&lx, out)) {
                return false;
            }
            continue;
        }

        /* `..@N.name` 是预处理器/宏卫生机制产出的局部标号（所有方言都需要）；
         * 其他 `..` 开头的标识符（`..start`、`wrt ..gotpc` 等）仅属于 NASM 方言。
         * 非 NASM 方言下普通用户标识符不允许以 `@` 开头，因此 `0..n`、`n..m`、
         * `0 ..n` 等区间全部直接在词法层切为 `..` 运算符（TC-502）。 */
        if (c == '.' && lx.p[1] == '.' &&
            (lx.nasm ? is_nasm_id_start((unsigned char)lx.p[2]) : lx.p[2] == '@')) {
            if (!scan_ident(&lx, out)) {
                return false;
            }
            continue;
        }

        if (lx.masm
                ? is_masm_id_start((unsigned char)c)
                : (lx.nasm ? is_nasm_id_start((unsigned char)c) : is_id_start((unsigned char)c))) {
            if (!scan_ident(&lx, out)) {
                return false;
            }
            continue;
        }

        /* NASM 方言：`$` 后接十六进制数字是数字字面量（`$1234`）。 */
        if (lx.nasm && c == '$' && is_hexdig((unsigned char)lx.p[1])) {
            if (!scan_number_nasm(&lx, out)) {
                return false;
            }
            continue;
        }

        if (is_digit((unsigned char)c)) {
            if (lx.nasm) {
                if (!scan_number_nasm(&lx, out)) {
                    return false;
                }
            } else if (lx.asm86) {
                if (!scan_number_asm86(&lx, out)) {
                    return false;
                }
            } else if (!scan_number(&lx, out)) {
                return false;
            }
            continue;
        }

        if (c == '\'' || c == '"' || c == '`') {
            if (!scan_string(&lx, out)) {
                return false;
            }
            continue;
        }

        if (opt->meta_enabled && c == opt->meta_prefix) {
            push_tok(&lx, out, LANG_TOK_META, lx.p, 1, line, col);
            lx.p++;
            continue;
        }

        if (c == ';') {
            push_tok(&lx, out, LANG_TOK_SEMI, lx.p, 1, line, col);
            lx.p++;
            continue;
        }

        /* 变参后缀 ... 优先于区间运算符 .. */
        if (lx.p[0] == '.' && lx.p[1] == '.' && lx.p[2] == '.') {
            push_tok(&lx, out, LANG_TOK_PUNCT, lx.p, 3, line, col);
            lx.p += 3;
            continue;
        }

        size_t op_len = 0;
        if (match_two_char(lx.p, &op_len)) {
            push_tok(&lx, out,
                     op_len == 2 && lx.p[0] == ':' && lx.p[1] == ':' ? LANG_TOK_SCOPE
                                                                     : LANG_TOK_PUNCT,
                     lx.p, op_len, line, col);
            lx.p += op_len;
            continue;
        }

        if (is_punct((unsigned char)c)) {
            if (c == '(' || c == '[') {
                lx.depth++;
            } else if ((c == ')' || c == ']') && lx.depth > 0) {
                lx.depth--;
            }
            push_tok(&lx, out, LANG_TOK_PUNCT, lx.p, 1, line, col);
            lx.p++;
            continue;
        }

        /* 恢复（ADR-0039 D2）：跳过该字符继续扫描，不中断整个文件。 */
        if (!lx.quiet) {
            diag_error_c_at("LX004", file, line, col, "unexpected character '%c'", c);
        }
        lx.p++;
        continue;
    }

    push_tok(&lx, out, LANG_TOK_EOF, "", 0, lx.line, (int)(lx.p - lx.line_start) + 1);
    return true;
}

static const char *lang_tok_kind_name(LangTokKind kind) {
    switch (kind) {
    case LANG_TOK_EOF:
        return "EOF";
    case LANG_TOK_NEWLINE:
        return "NEWLINE";
    case LANG_TOK_SEMI:
        return "SEMI";
    case LANG_TOK_IDENT:
        return "IDENT";
    case LANG_TOK_NUMBER:
        return "NUMBER";
    case LANG_TOK_FLOAT:
        return "FLOAT";
    case LANG_TOK_STRING:
        return "STRING";
    case LANG_TOK_META:
        return "META";
    case LANG_TOK_PUNCT:
        return "PUNCT";
    case LANG_TOK_SCOPE:
        return "SCOPE";
    }
    return "?";
}

static void sbuf_put_escaped(SBuf *out, const char *s, size_t n) {
    for (size_t i = 0; i < n; i++) {
        char c = s[i];
        switch (c) {
        case '\\':
            sbuf_putn(out, "\\\\", 2);
            break;
        case '"':
            sbuf_putn(out, "\\\"", 2);
            break;
        case '\n':
            sbuf_putn(out, "\\n", 2);
            break;
        case '\r':
            sbuf_putn(out, "\\r", 2);
            break;
        case '\t':
            sbuf_putn(out, "\\t", 2);
            break;
        default:
            sbuf_putc(out, c);
            break;
        }
    }
}

void lang_lex_dump_tokens(const LangTokVec *tv, SBuf *out) {
    for (size_t i = 0; i < tv->n; i++) {
        const LangTok *t = &tv->v[i];
        sbuf_printf(out, "%d:%d %s \"", t->line, t->col, lang_tok_kind_name(t->kind));
        sbuf_put_escaped(out, t->text, strlen(t->text));
        sbuf_putc(out, '"');
        sbuf_putc(out, '\n');
    }
}

bool lang_lex(const char *file, const char *text, const LangLexOptions *opt, LangPool *pool,
              LangTokVec *out) {
    LangLexOptions defaults;

    if (!text) {
        text = "";
    }
    if (!opt) {
        lang_lex_options_init(&defaults);
        opt = &defaults;
    } else if (opt->meta_prefix == 0) {
        /* 0 表示使用默认前缀 */
        defaults = *opt;
        defaults.meta_prefix = '#';
        opt = &defaults;
    }
    /* 词法恢复（ADR-0039 D2/D1）：扫完全文后仍按「有没有错误」决定成败，
     * 让上层在词法出错时不去解析不可靠的记号流。 */
    int before = diag_error_count();
    out->masm = opt->masm ? 1 : 0; /* 方言随记号流带给解析器（ADR-0231 D2） */
    (void)scan_source(opt, pool, out, file, text);
    return diag_error_count() == before;
}
