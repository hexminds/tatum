/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "lang_float_expr.h"

#include "lang_eval.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* lang_float_expr.c: ADR-0278 D1 的共享浮点常量表达式实现。
 *
 * 求值口径：每一步都写入 double 再读回，禁止编译器的扩展精度跨步泄漏；
 * 位转换只做整数移位/掩码，保证三个宿主逐字节一致（INV-08）。 */

/* ---------------- 标量运算 ---------------- */

static LangFloatStatus classify(double v) {
    return isfinite(v) ? LANG_FLOAT_OK : LANG_FLOAT_NONFINITE;
}

LangFloatStatus lang_float_binary(const char *op, double a, double b, double *out) {
    if (strcmp(op, "+") == 0) {
        *out = a + b;
    } else if (strcmp(op, "-") == 0) {
        *out = a - b;
    } else if (strcmp(op, "*") == 0) {
        *out = a * b;
    } else if (strcmp(op, "/") == 0) {
        if (b == 0.0) {
            return LANG_FLOAT_DIV_ZERO;
        }
        *out = a / b;
    } else {
        return LANG_FLOAT_UNSUPPORTED;
    }
    return classify(*out);
}

LangFloatStatus lang_float_unary(const char *op, double a, double *out) {
    if (strcmp(op, "+") == 0) {
        *out = a;
    } else if (strcmp(op, "-") == 0) {
        *out = -a;
    } else {
        return LANG_FLOAT_UNSUPPORTED;
    }
    return classify(*out);
}

bool lang_float_parse_literal(const char *text, double *out) {
    char *end = NULL;

    if (!text || !text[0]) {
        return false;
    }
    /* 程序从不调用 setlocale，宿主默认 "C" locale：小数点恒为 '.'。 */
    double d = strtod(text, &end);
    if (end == text || *end != '\0') {
        return false;
    }
    *out = d;
    return true;
}

/* ---------------- 表达式树求值 ---------------- */

bool lang_float_expr_has_float(const LangExpr *e) {
    if (!e) {
        return false;
    }
    switch (e->kind) {
    case LANG_EXPR_FLOAT:
        return true;
    case LANG_EXPR_UNARY:
        return lang_float_expr_has_float(e->u.unary.operand);
    case LANG_EXPR_BINARY:
        return lang_float_expr_has_float(e->u.binary.lhs) ||
               lang_float_expr_has_float(e->u.binary.rhs);
    default:
        return false;
    }
}

static LangFloatExprStatus map_status(LangFloatStatus st) {
    switch (st) {
    case LANG_FLOAT_OK:
        return LANG_FEXPR_OK;
    case LANG_FLOAT_DIV_ZERO:
        return LANG_FEXPR_DIV_ZERO;
    case LANG_FLOAT_UNSUPPORTED:
        return LANG_FEXPR_UNSUPPORTED;
    default:
        return LANG_FEXPR_NONFINITE;
    }
}

LangFloatExprStatus lang_float_expr_eval(const LangExpr *e, double *out) {
    if (!e) {
        return LANG_FEXPR_UNSUPPORTED;
    }
    switch (e->kind) {
    case LANG_EXPR_NUMBER: {
        int64_t v;
        if (!lang_parse_int(e->u.text, &v)) {
            return LANG_FEXPR_UNSUPPORTED;
        }
        *out = (double)v; /* 超过 2^53 的整数按就近偶数舍入 */
        return LANG_FEXPR_OK;
    }
    case LANG_EXPR_FLOAT: {
        double d;
        if (!lang_float_parse_literal(e->u.text, &d)) {
            return LANG_FEXPR_UNSUPPORTED;
        }
        *out = d;
        return isfinite(d) ? LANG_FEXPR_OK : LANG_FEXPR_NONFINITE;
    }
    case LANG_EXPR_UNARY: {
        double v;
        LangFloatExprStatus st = lang_float_expr_eval(e->u.unary.operand, &v);
        if (st != LANG_FEXPR_OK) {
            return st;
        }
        return map_status(lang_float_unary(e->u.unary.op, v, out));
    }
    case LANG_EXPR_BINARY: {
        double a, b;
        LangFloatExprStatus st = lang_float_expr_eval(e->u.binary.lhs, &a);
        if (st != LANG_FEXPR_OK) {
            return st;
        }
        st = lang_float_expr_eval(e->u.binary.rhs, &b);
        if (st != LANG_FEXPR_OK) {
            return st;
        }
        return map_status(lang_float_binary(e->u.binary.op, a, b, out));
    }
    case LANG_EXPR_IDENT:
    case LANG_EXPR_CURRENT:
    case LANG_EXPR_SECBASE:
    case LANG_EXPR_SCOPE:
    case LANG_EXPR_QUALIFIED:
    case LANG_EXPR_WRT:
    case LANG_EXPR_MEMBER:
        /* 符号/地址/成员引用：浮点初值里不允许（AS137）。 */
        return LANG_FEXPR_SYMBOL;
    default:
        /* 字符串、调用等非数值操作数（AS297）。 */
        return LANG_FEXPR_UNSUPPORTED;
    }
}

/* ---------------- 规范十进制渲染 ---------------- */

size_t lang_float_format(double v, char *buf, size_t cap) {
    int n;

    if (!buf || cap == 0) {
        return 0;
    }
    /* 17 位有效数字是 binary64 的 round-trip 保证。 */
    n = snprintf(buf, cap, "%.17g", v);
    if (n < 0) {
        buf[0] = '\0';
        return 0;
    }
    if ((size_t)n >= cap) {
        return cap - 1;
    }
    /* 恒含 '.' 或指数：`1` -> `1.0`、`-0` -> `-0.0`。 */
    if (!strchr(buf, '.') && !strchr(buf, 'e') && !strchr(buf, 'E')) {
        if ((size_t)n + 2 < cap) {
            buf[n++] = '.';
            buf[n++] = '0';
            buf[n] = '\0';
        }
    }
    return (size_t)n;
}

/* ---------------- binary64 -> 目标宽度 ---------------- */

/* 把 v 右移 shift 位并按就近偶数舍入（shift >= 1）。 */
static uint64_t round_shift(uint64_t v, int shift) {
    uint64_t q;
    uint64_t rem;
    uint64_t half;

    if (shift <= 0) {
        return v;
    }
    if (shift >= 64) {
        /* 只剩粘滞位：值 < 1，向下舍入为 0。 */
        q = 0;
        return q;
    }
    q = v >> shift;
    rem = v & ((1ull << shift) - 1);
    half = 1ull << (shift - 1);
    if (rem > half || (rem == half && (q & 1))) {
        q++;
    }
    return q;
}

/* 拆解 binary64：返回符号、无偏指数与隐含位恢复后的 53 位有效数。
 * 零返回 false。 */
static bool f64_split(uint64_t u, int *sign, int *exp, uint64_t *sig) {
    int e = (int)((u >> 52) & 0x7FF);
    uint64_t frac = u & ((1ull << 52) - 1);

    *sign = (int)(u >> 63);
    if (e == 0 && frac == 0) {
        return false; /* ±0 */
    }
    if (e == 0) {
        int shift = 0; /* 次正规：规格化到 1.xxx */
        while (!(frac & (1ull << 52))) {
            frac <<= 1;
            shift++;
        }
        frac &= ~(1ull << 52);
        *exp = -1022 - shift;
    } else {
        *exp = e - 1023;
    }
    *sig = (1ull << 52) | frac;
    return true;
}

bool lang_float_to_f32(double v, uint32_t *bits) {
    uint64_t u;
    int sign, exp;
    uint64_t sig;

    memcpy(&u, &v, sizeof u);
    if (((u >> 52) & 0x7FF) == 0x7FF) {
        return false; /* 非有限：调用方先拒 */
    }
    if (!f64_split(u, &sign, &exp, &sig)) {
        *bits = (uint32_t)sign << 31;
        return true;
    }
    if (exp >= -126) {
        uint64_t m = round_shift(sig, 52 - 23); /* 24 位有效数 */
        if (m == (1ull << 24)) {
            m >>= 1;
            exp++;
        }
        if (exp > 127) {
            return false; /* 溢出 binary32 */
        }
        *bits = ((uint32_t)sign << 31) | ((uint32_t)(exp + 127) << 23) | ((uint32_t)m & 0x7FFFFF);
        return true;
    }
    /* 次正规：量化步长 2^-149，value / 2^-149 = sig * 2^(exp + 97)。 */
    {
        int shift = -exp - 97;
        uint64_t m = shift >= 64 ? 0 : round_shift(sig, shift);
        if (m > (1ull << 23)) {
            /* 舍入进位跨过最小正规数：等价于指数 1、尾数 0，位模式仍然正确。 */
            m = 1ull << 23;
        }
        *bits = ((uint32_t)sign << 31) | (uint32_t)m;
        return true;
    }
}

void lang_float_to_f80(double v, uint64_t *lo, uint64_t *hi) {
    uint64_t u;
    int sign, exp;
    uint64_t sig;

    memcpy(&u, &v, sizeof u);
    sign = (int)(u >> 63);
    if (!f64_split(u, &sign, &exp, &sig)) {
        *lo = 0;
        *hi = (uint64_t)sign << 15;
        return;
    }
    /* x87 80 位：显式整数位在 bit 63，指数偏置 16383。sig 已含隐含位，
     * 左移 11 位即把 1.xxx 落到显式整数位（次正规输入已被规格化）。 */
    *lo = sig << 11;
    *hi = ((uint64_t)sign << 15) | (uint64_t)(exp + 16383);
}

void lang_float_to_f128(double v, uint64_t *lo, uint64_t *hi) {
    uint64_t u;
    int sign, exp;
    uint64_t sig;
    uint64_t frac;

    memcpy(&u, &v, sizeof u);
    sign = (int)(u >> 63);
    if (!f64_split(u, &sign, &exp, &sig)) {
        *lo = 0;
        *hi = (uint64_t)sign << 63;
        return;
    }
    frac = sig & ((1ull << 52) - 1);
    /* binary128：sign(1) exp(15) frac(112)；frac112 = frac52 << 60。 */
    *hi = ((uint64_t)sign << 63) | ((uint64_t)(exp + 16383) << 48) | (frac >> 4);
    *lo = frac << 60;
}
