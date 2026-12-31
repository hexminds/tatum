/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "lang_eval.h"

#include "diag.h"

#include <limits.h>
#include <string.h>

bool lang_parse_int(const char *s, int64_t *out) {
    int base = 10;
    const char *p = s;
    uint64_t acc = 0;

    if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
        base = 16;
        p += 2;
    } else if (p[0] == '0' && (p[1] == 'b' || p[1] == 'B')) {
        base = 2;
        p += 2;
    } else if (p[0] == '0' && (p[1] == 'o' || p[1] == 'O')) {
        base = 8;
        p += 2;
    }
    if (!*p) {
        return false;
    }
    for (; *p; p++) {
        int d;
        if (*p >= '0' && *p <= '9') {
            d = *p - '0';
        } else if (*p >= 'a' && *p <= 'f') {
            d = *p - 'a' + 10;
        } else if (*p >= 'A' && *p <= 'F') {
            d = *p - 'A' + 10;
        } else {
            return false;
        }
        if (d >= base) {
            return false;
        }
        if (acc > (UINT64_MAX - (uint64_t)d) / (uint64_t)base) {
            return false;
        }
        acc = acc * (uint64_t)base + (uint64_t)d;
    }
    *out = (int64_t)acc;
    return true;
}

/* ASM86/MASM 数字：默认十进制；末位字母是进制后缀（H/Q/B/D/T/O）。与 NASM 不同，
 * 前导 0 不切换八进制，也没有 `_` 分隔符或 `0x`/`0b` 前缀。 */
bool lang_parse_int_asm86(const char *s, int64_t *out) {
    int base = 10;
    const char *p = s;
    size_t len;
    uint64_t acc = 0;

    if (!s || !*s) {
        return false;
    }
    len = strlen(s);
    switch (s[len - 1]) {
    case 'h':
    case 'H':
        base = 16;
        len--;
        break;
    case 'q':
    case 'Q':
    case 'o':
    case 'O':
        base = 8;
        len--;
        break;
    case 'b':
    case 'B':
        base = 2;
        len--;
        break;
    case 'd':
    case 'D':
    case 't':
    case 'T':
        base = 10;
        len--;
        break;
    default:
        break;
    }
    if (len == 0) {
        return false;
    }
    for (size_t i = 0; i < len; i++, p++) {
        int d;
        if (*p >= '0' && *p <= '9') {
            d = *p - '0';
        } else if (*p >= 'a' && *p <= 'f') {
            d = *p - 'a' + 10;
        } else if (*p >= 'A' && *p <= 'F') {
            d = *p - 'A' + 10;
        } else {
            return false;
        }
        if (d >= base) {
            return false;
        }
        if (acc > (UINT64_MAX - (uint64_t)d) / (uint64_t)base) {
            return false;
        }
        acc = acc * (uint64_t)base + (uint64_t)d;
    }
    *out = (int64_t)acc;
    return true;
}

bool lang_eval_unary(const char *op, int64_t v, int64_t *out) {
    if (strcmp(op, "+") == 0) {
        *out = v;
    } else if (strcmp(op, "-") == 0) {
        *out = (int64_t)(0u - (uint64_t)v);
    } else if (strcmp(op, "~") == 0) {
        *out = ~v;
    } else if (strcmp(op, "!") == 0) {
        *out = v == 0 ? 1 : 0;
    } else {
        return false; /* 语法分析保证不可达 */
    }
    return true;
}

bool lang_eval_binary(const char *file, int line, int col, const char *op, int64_t l, int64_t r,
                      int64_t *out) {
    if (strcmp(op, "+") == 0) {
        *out = (int64_t)((uint64_t)l + (uint64_t)r);
        return true;
    }
    if (strcmp(op, "-") == 0) {
        *out = (int64_t)((uint64_t)l - (uint64_t)r);
        return true;
    }
    if (strcmp(op, "*") == 0) {
        *out = (int64_t)((uint64_t)l * (uint64_t)r);
        return true;
    }
    if (strcmp(op, "/") == 0 || strcmp(op, "%") == 0) {
        if (r == 0) {
            diag_error_c_at("EX012", file, line, col, "division by zero");
            return false;
        }
        if (l == INT64_MIN && r == -1) {
            diag_error_c_at("EX013", file, line, col, "integer overflow in division");
            return false;
        }
        *out = strcmp(op, "/") == 0 ? l / r : l % r;
        return true;
    }
    if (strcmp(op, "<<") == 0 || strcmp(op, ">>") == 0) {
        if (r < 0 || r >= 64) {
            diag_error_c_at("EX011", file, line, col, "shift count out of range (0..63)");
            return false;
        }
        if (strcmp(op, "<<") == 0) {
            *out = (int64_t)((uint64_t)l << (unsigned)r);
        } else if (l >= 0) {
            *out = (int64_t)((uint64_t)l >> (unsigned)r);
        } else {
            /* 算术右移：显式补符号位，避免实现相关行为 */
            *out = (int64_t)~(((uint64_t)~l) >> (unsigned)r);
        }
        return true;
    }
    if (strcmp(op, "&") == 0) {
        *out = l & r;
        return true;
    }
    if (strcmp(op, "|") == 0) {
        *out = l | r;
        return true;
    }
    if (strcmp(op, "^") == 0) {
        *out = l ^ r;
        return true;
    }
    if (strcmp(op, "==") == 0 || strcmp(op, "=") == 0 || strcmp(op, "!=") == 0 ||
        strcmp(op, "<>") == 0 || strcmp(op, "<") == 0 || strcmp(op, "<=") == 0 ||
        strcmp(op, ">") == 0 || strcmp(op, ">=") == 0) {
        bool res;
        if (strcmp(op, "==") == 0 || strcmp(op, "=") == 0) {
            res = l == r;
        } else if (strcmp(op, "!=") == 0 || strcmp(op, "<>") == 0) {
            res = l != r;
        } else if (strcmp(op, "<") == 0) {
            res = l < r;
        } else if (strcmp(op, "<=") == 0) {
            res = l <= r;
        } else if (strcmp(op, ">") == 0) {
            res = l > r;
        } else {
            res = l >= r;
        }
        *out = res ? 1 : 0;
        return true;
    }
    diag_error_c_at("EX014", file, line, col, "unsupported operator '%s'", op);
    return false;
}
