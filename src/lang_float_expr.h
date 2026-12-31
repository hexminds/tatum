/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef TATUM_LANG_FLOAT_EXPR_H
#define TATUM_LANG_FLOAT_EXPR_H

/* ADR-0278 D1：浮点常量表达式的共享求值与位转换。
 *
 * 只在 `--syntax=tatum` 生效。宏层（lang_exec_*）经作用域求值后调用这里的
 * 标量运算；汇编数据初值（lang_asm_data）用表达式树求值入口。所有中间值都
 * 存进 double（binary64），位转换全部用整数位操作，绝不经过 long double /
 * strtold / 宿主浮点格式化，因此 Windows / Linux / macOS 产物逐字节相同
 * （INV-08）。 */

#include "lang_ast.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* 单步标量运算的结果分类。 */
typedef enum {
    LANG_FLOAT_OK = 0,
    LANG_FLOAT_DIV_ZERO,    /* 除数为 0 */
    LANG_FLOAT_UNSUPPORTED, /* 不支持的运算符（只收 + - * / 与一元 + -） */
    LANG_FLOAT_NONFINITE    /* 结果非有限（binary64 溢出） */
} LangFloatStatus;

/* 二元/一元标量运算（op 为记号原文）。 */
LangFloatStatus lang_float_binary(const char *op, double a, double b, double *out);
LangFloatStatus lang_float_unary(const char *op, double a, double *out);

/* 字面量原文 -> binary64；整串必须被消费。非有限值的诊断由调用方决定。 */
bool lang_float_parse_literal(const char *text, double *out);

/* 汇编数据初值的表达式树求值（无符号解析：遇到标识符返回 SYMBOL）。 */
typedef enum {
    LANG_FEXPR_OK = 0,
    LANG_FEXPR_SYMBOL,      /* 含符号引用（调用方报 AS137） */
    LANG_FEXPR_UNSUPPORTED, /* 不支持的运算符/非数值操作数（AS297） */
    LANG_FEXPR_DIV_ZERO,    /* 除以零（AS296） */
    LANG_FEXPR_NONFINITE    /* 结果非有限（AS298） */
} LangFloatExprStatus;

LangFloatExprStatus lang_float_expr_eval(const LangExpr *e, double *out);

/* 表达式树里是否至少有一个浮点字面量（决定是否走浮点路径）。 */
bool lang_float_expr_has_float(const LangExpr *e);

/* 规范十进制渲染：17 位有效数字、恒含 '.' 或指数、-0.0 保号、与 C locale
 * 无关（程序不调用 setlocale）。返回写入长度（不含结尾 NUL）。 */
size_t lang_float_format(double v, char *buf, size_t cap);

/* binary64 -> 目标宽度的整数位模式。lang_float_to_f32 在结果溢出 binary32
 * 时返回 false（调用方报 AS298）。 */
bool lang_float_to_f32(double v, uint32_t *bits);
void lang_float_to_f80(double v, uint64_t *lo, uint64_t *hi);
void lang_float_to_f128(double v, uint64_t *lo, uint64_t *hi);

#endif /* TATUM_LANG_FLOAT_EXPR_H */
