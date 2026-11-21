#include "expr.h"

#include "diag.h"
#include "strutil.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* 语义约定（见 docs/05-high-level-design.md）：
 * - int64 有符号，算术在 uint64 上进行（回绕、无 UB）。
 * - 除法/取模为 C 截断语义；除零与 INT64_MIN / -1 报错。
 * - 移位计数 <0 或 >=64 报错；右移为算术右移。
 * - &&/||/?: 双侧都求值（对齐 NASM 的简单求值），比较与逻辑返回 0/1。
 */

typedef struct {
    const TokVec *tv;
    size_t pos;
    size_t end;
    const char *file;
    bool ok;
} Parser;

/* 表达式错误出口：所有调用点都必须给出码（TC-075）。 */
static void perr(Parser *p, int line, const char *code, const char *msg) {
    diag_error_c(code, p->file, line, "%s", msg);
    p->ok = false;
}

static const Tok *peek(Parser *p) {
    if (p->pos < p->end) {
        return &p->tv->v[p->pos];
    }
    return NULL;
}

static bool at_op(Parser *p, const char *op) {
    const Tok *t = peek(p);
    return t && t->kind == TK_PUNCT && strcmp(t->text, op) == 0;
}

static bool accept_op(Parser *p, const char *op) {
    if (at_op(p, op)) {
        p->pos++;
        return true;
    }
    return false;
}

/* ---------------- 字面量 ---------------- */

static bool digit_value(char c, int base, int *out) {
    int v;
    if (c >= '0' && c <= '9') {
        v = c - '0';
    } else if (c >= 'a' && c <= 'z') {
        v = c - 'a' + 10;
    } else if (c >= 'A' && c <= 'Z') {
        v = c - 'A' + 10;
    } else {
        return false;
    }
    if (v >= base) {
        return false;
    }
    *out = v;
    return true;
}

static uint64_t parse_number(Parser *p, const Tok *t) {
    const char *s = t->text;
    int base = 10;
    if (s[0] == '$') {
        base = 16;
        s++;
    } else if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
        base = 16;
        s += 2;
    } else if (s[0] == '0' && (s[1] == 'b' || s[1] == 'B')) {
        base = 2;
        s += 2;
    } else if (s[0] == '0' && (s[1] == 'o' || s[1] == 'O')) {
        base = 8;
        s += 2;
    }

    uint64_t v = 0;
    int ndigits = 0;
    for (; *s; s++) {
        if (*s == '_') {
            continue; /* 分隔符 */
        }
        int d;
        if (!digit_value(*s, base, &d)) {
            diag_error_c("EX001", p->file, t->line,
                       "invalid digit '%c' in numeric literal '%s'",
                       *s, t->text);
            p->ok = false;
            return 0;
        }
        if (v > (UINT64_MAX - (uint64_t)d) / (uint64_t)base) {
            diag_error_c("EX002", p->file, t->line,
                       "numeric literal '%s' overflows 64 bits", t->text);
            p->ok = false;
            return 0;
        }
        v = v * (uint64_t)base + (uint64_t)d;
        ndigits++;
    }
    if (ndigits == 0) {
        diag_error_c("EX003", p->file, t->line,
                   "numeric literal '%s' has no digits", t->text);
        p->ok = false;
        return 0;
    }
    return v;
}

/* 解码单引号字符常量的正文到 out[0..7]（最多 8 字节，小端序由调用方打包）。
 * 转义集合与 lang 前端的 decode_quoted 完全一致（ADR-0068 D9）：
 * `\\` `\'` `\"` `\n` `\r` `\t` `\0` `\xHH`；其他转义报 EX055。
 *
 * `p` 为 NULL 时只数字节不报错（供 PP027 的判据使用）：此时失败只把
 * 返回值置 false，调用方按「非法常量」处理即可——真正的报错发生在
 * expr_eval 的解码路径上，同一份文本不会被静默放过。 */
static bool decode_charconst(const char *s, size_t len, unsigned char out[8],
                             size_t *n, Parser *p, int line) {
    size_t k = 0;

    for (size_t i = 1; i + 1 < len; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c == '\\') {
            i++;
            if (i + 1 >= len) {
                if (p) {
                    perr(p, line, "EX055",
                         "unterminated escape sequence in character constant");
                }
                return false;
            }
            char e = s[i];
            switch (e) {
            case '\\':
                c = '\\';
                break;
            case '\'':
                c = '\'';
                break;
            case '"':
                c = '"';
                break;
            case 'n':
                c = '\n';
                break;
            case 'r':
                c = '\r';
                break;
            case 't':
                c = '\t';
                break;
            case '0':
                c = 0;
                break;
            case 'x': {
                int hi = 0, lo = 0;
                if (i + 3 >= len || !digit_value(s[i + 1], 16, &hi) ||
                    !digit_value(s[i + 2], 16, &lo)) {
                    if (p) {
                        perr(p, line, "EX055",
                             "invalid \\x escape in character constant");
                    }
                    return false;
                }
                c = (unsigned char)(hi * 16 + lo);
                i += 2;
                break;
            }
            default: {
                if (p) {
                    char msg[80];
                    snprintf(msg, sizeof msg,
                             "unknown escape sequence '\\%c' in character "
                             "constant",
                             e);
                    perr(p, line, "EX055", msg);
                }
                return false;
            }
            }
        }
        if (k >= 8) {
            if (p) {
                perr(p, line, "EX006",
                     "character constant too long (max 8 bytes)");
            }
            return false;
        }
        out[k++] = c;
    }
    *n = k;
    return true;
}

/* 字符常量：单引号、解码转义后 1..8 字节、小端打包（'ab' = 0x6261）。 */
static uint64_t parse_charconst(Parser *p, const Tok *t) {
    const char *s = t->text;
    size_t len = strlen(s);
    if (s[0] != '\'') {
        diag_error_c("EX004", p->file, t->line,
                   "only single-quoted character constants are allowed "
                   "in expressions");
        p->ok = false;
        return 0;
    }
    unsigned char bytes[8];
    size_t n = 0;
    if (!decode_charconst(s, len, bytes, &n, p, t->line)) {
        return 0;
    }
    if (n == 0) {
        diag_error_c("EX005", p->file, t->line, "empty character constant");
        p->ok = false;
        return 0;
    }
    uint64_t v = 0;
    for (size_t i = 0; i < n; i++) {
        v |= (uint64_t)bytes[i] << (8 * i);
    }
    return v;
}

size_t expr_charconst_nbytes(const char *text) {
    unsigned char bytes[8];
    size_t n = 0;

    if (!text || text[0] != '\'') {
        return 0;
    }
    if (!decode_charconst(text, strlen(text), bytes, &n, NULL, 0)) {
        return 0;
    }
    return n;
}

/* ---------------- 递归下降 ---------------- */

static uint64_t parse_ternary(Parser *p);

static uint64_t parse_primary(Parser *p) {
    const Tok *t = peek(p);
    if (!t) {
        perr(p, p->pos > 0 ? p->tv->v[p->pos - 1].line : 0, "EX052",
             "unexpected end of expression");
        return 0;
    }
    if (t->kind == TK_NUMBER) {
        p->pos++;
        return parse_number(p, t);
    }
    if (t->kind == TK_STRING) {
        p->pos++;
        return parse_charconst(p, t);
    }
    if (t->kind == TK_PUNCT && strcmp(t->text, "(") == 0) {
        p->pos++;
        uint64_t v = parse_ternary(p);
        if (p->ok && !accept_op(p, ")")) {
            perr(p, t->line, "EX053", "expected ')' in expression");
            return 0;
        }
        return v;
    }
    if (t->kind == TK_IDENT) {
        diag_error_c("EX007", p->file, t->line,
                   "undefined identifier '%s' in expression", t->text);
        p->ok = false;
        return 0;
    }
    diag_error_c("EX008", p->file, t->line, "unexpected token '%s' in expression",
               t->text);
    p->ok = false;
    return 0;
}

static uint64_t parse_unary(Parser *p) {
    const Tok *t = peek(p);
    if (t && t->kind == TK_PUNCT) {
        int line = t->line;
        if (accept_op(p, "+")) {
            return parse_unary(p);
        }
        if (accept_op(p, "-")) {
            uint64_t v = parse_unary(p);
            return ~v + 1; /* 无 UB 的取负 */
        }
        if (accept_op(p, "~")) {
            uint64_t v = parse_unary(p);
            return ~v;
        }
        if (accept_op(p, "!")) {
            uint64_t v = parse_unary(p);
            return v == 0 ? 1 : 0;
        }
        (void)line;
    }
    return parse_primary(p);
}

/* 算术右移（可移植实现，避免依赖有符号右移语义） */
static uint64_t arith_shr(uint64_t a, unsigned n) {
    int64_t sa = (int64_t)a;
    if (sa >= 0) {
        return (uint64_t)sa >> n;
    }
    return ~((~(uint64_t)sa) >> n);
}

/* 检查移位计数，返回 false 表示出错 */
static bool check_shift(Parser *p, uint64_t count, int line) {
    int64_t sc = (int64_t)count;
    if (sc < 0 || sc >= 64) {
        diag_error_c("EX011", p->file, line,
                   "shift count out of range (0..63)");
        p->ok = false;
        return false;
    }
    return true;
}

static uint64_t parse_mul(Parser *p) {
    uint64_t a = parse_unary(p);
    while (p->ok) {
        const Tok *t = peek(p);
        if (accept_op(p, "*")) {
            a = a * parse_unary(p);
        } else if (accept_op(p, "/")) {
            uint64_t b = parse_unary(p);
            if (!p->ok) {
                return 0;
            }
            if (b == 0) {
                perr(p, t ? t->line : 0, "EX012", "division by zero");
                return 0;
            }
            if (a == (uint64_t)INT64_MIN && b == (uint64_t)-1) {
                perr(p, t ? t->line : 0, "EX013",
                     "division overflow (INT64_MIN / -1)");
                return 0;
            }
            a = (uint64_t)((int64_t)a / (int64_t)b);
        } else if (accept_op(p, "%")) {
            uint64_t b = parse_unary(p);
            if (!p->ok) {
                return 0;
            }
            if (b == 0) {
                perr(p, t ? t->line : 0, "EX012", "division by zero");
                return 0;
            }
            if (a == (uint64_t)INT64_MIN && b == (uint64_t)-1) {
                perr(p, t ? t->line : 0, "EX013",
                     "division overflow (INT64_MIN %% -1)");
                return 0;
            }
            a = (uint64_t)((int64_t)a % (int64_t)b);
        } else {
            break;
        }
    }
    return a;
}

static uint64_t parse_add(Parser *p) {
    uint64_t a = parse_mul(p);
    while (p->ok) {
        if (accept_op(p, "+")) {
            a = a + parse_mul(p);
        } else if (accept_op(p, "-")) {
            a = a - parse_mul(p);
        } else {
            break;
        }
    }
    return a;
}

static uint64_t parse_shift(Parser *p) {
    uint64_t a = parse_add(p);
    while (p->ok) {
        const Tok *t = peek(p);
        if (accept_op(p, "<<")) {
            uint64_t b = parse_add(p);
            if (!p->ok) {
                return 0;
            }
            if (!check_shift(p, b, t ? t->line : 0)) {
                return 0;
            }
            a = a << b;
        } else if (accept_op(p, ">>")) {
            uint64_t b = parse_add(p);
            if (!p->ok) {
                return 0;
            }
            if (!check_shift(p, b, t ? t->line : 0)) {
                return 0;
            }
            a = arith_shr(a, (unsigned)b);
        } else {
            break;
        }
    }
    return a;
}

static uint64_t parse_rel(Parser *p) {
    uint64_t a = parse_shift(p);
    while (p->ok) {
        if (accept_op(p, "<")) {
            a = (int64_t)a < (int64_t)parse_shift(p) ? 1 : 0;
        } else if (accept_op(p, ">")) {
            a = (int64_t)a > (int64_t)parse_shift(p) ? 1 : 0;
        } else if (accept_op(p, "<=")) {
            a = (int64_t)a <= (int64_t)parse_shift(p) ? 1 : 0;
        } else if (accept_op(p, ">=")) {
            a = (int64_t)a >= (int64_t)parse_shift(p) ? 1 : 0;
        } else {
            break;
        }
    }
    return a;
}

static uint64_t parse_eq(Parser *p) {
    uint64_t a = parse_rel(p);
    while (p->ok) {
        if (accept_op(p, "==")) {
            a = a == parse_rel(p) ? 1 : 0;
        } else if (accept_op(p, "!=")) {
            a = a != parse_rel(p) ? 1 : 0;
        } else {
            break;
        }
    }
    return a;
}

static uint64_t parse_band(Parser *p) {
    uint64_t a = parse_eq(p);
    while (p->ok && accept_op(p, "&")) {
        a = a & parse_eq(p);
    }
    return a;
}

static uint64_t parse_bxor(Parser *p) {
    uint64_t a = parse_band(p);
    while (p->ok && accept_op(p, "^")) {
        a = a ^ parse_band(p);
    }
    return a;
}

static uint64_t parse_bor(Parser *p) {
    uint64_t a = parse_bxor(p);
    while (p->ok && accept_op(p, "|")) {
        a = a | parse_bxor(p);
    }
    return a;
}

static uint64_t parse_land(Parser *p) {
    uint64_t a = parse_bor(p);
    while (p->ok && accept_op(p, "&&")) {
        uint64_t b = parse_bor(p); /* 双侧求值 */
        a = (a != 0 && b != 0) ? 1 : 0;
    }
    return a;
}

static uint64_t parse_lor(Parser *p) {
    uint64_t a = parse_land(p);
    while (p->ok && accept_op(p, "||")) {
        uint64_t b = parse_land(p); /* 双侧求值 */
        a = (a != 0 || b != 0) ? 1 : 0;
    }
    return a;
}

static uint64_t parse_ternary(Parser *p) {
    uint64_t cond = parse_lor(p);
    if (p->ok && accept_op(p, "?")) {
        uint64_t tv = parse_ternary(p);
        if (p->ok && !accept_op(p, ":")) {
            const Tok *t = peek(p);
            perr(p, t ? t->line : 0, "EX054",
                 "expected ':' in conditional expression");
            return 0;
        }
        uint64_t fv = parse_ternary(p); /* 双侧求值 */
        return cond != 0 ? tv : fv;
    }
    return cond;
}

/* ---------------- 入口 ---------------- */

/* 判定纯数字字符串（用于 %N 形参记号识别） */
static bool all_digits(const char *s) {
    if (!*s) {
        return false;
    }
    for (; *s; s++) {
        if (*s < '0' || *s > '9') {
            return false;
        }
    }
    return true;
}

/* 构建变换副本：
 * - TK_LITPCT("%")  → TK_PUNCT "%"（取模运算符）
 * - TK_MREF(纯数字) → TK_PUNCT "%" + TK_NUMBER（残留形参记号的明确语义）
 */
static void build_work_copy(const TokVec *tv, size_t begin, size_t end,
                            TokVec *out) {
    tv_init(out);
    for (size_t i = begin; i < end; i++) {
        const Tok *t = &tv->v[i];
        if (t->kind == TK_LITPCT && strcmp(t->text, "%") == 0) {
            Tok c = tok_clone(t);
            c.kind = TK_PUNCT;
            tv_push(out, c);
        } else if (t->kind == TK_MREF && all_digits(t->text)) {
            Tok pct = *t;
            pct.kind = TK_PUNCT;
            pct.text = str_dup("%");
            pct.ws = NULL;
            tv_push(out, pct);
            Tok num = *t;
            num.kind = TK_NUMBER;
            num.text = str_dup(t->text);
            num.sp_before = 0;
            num.sp_count = 0;
            num.ws = NULL;
            tv_push(out, num);
        } else {
            tv_push(out, tok_clone(t));
        }
    }
}

bool expr_eval(const TokVec *tv, size_t begin, size_t end,
               int64_t *out, const char *file) {
    TokVec work;
    build_work_copy(tv, begin, end, &work);

    Parser p;
    p.tv = &work;
    p.pos = 0;
    p.end = work.n;
    p.file = file;
    p.ok = true;

    if (work.n == 0) {
        diag_error_c("EX010", file, tv->n > 0 ? tv->v[begin ? begin - 1 : 0].line : 0,
                   "empty expression");
        tv_free(&work);
        return false;
    }

    uint64_t v = parse_ternary(&p);
    if (p.ok && p.pos != p.end) {
        const Tok *t = &work.v[p.pos];
        diag_error_c("EX009", file, t->line,
                   "unexpected trailing token '%s' in expression", t->text);
        p.ok = false;
    }
    tv_free(&work);
    if (!p.ok) {
        return false;
    }
    *out = (int64_t)v;
    return true;
}
