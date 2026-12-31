/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef TATUM_LANG_EVAL_H
#define TATUM_LANG_EVAL_H

/* tatum 新语言的 int64 表达式求值原语（docs/syntax-v0.1.md 8.3）。
 * 供执行器（lang_exec）与汇编器（lang_asm）共享，保证两处语义一致：
 * 整数为 64 位有符号；加减乘按无符号回绕；>> 为算术右移。 */

#include <stdbool.h>
#include <stdint.h>

/* 解析数字字面量原文（十进制或 0x/0X、0b/0B、0o/0O 前缀）为 int64。
 * 非法字符或超出 64 位范围时返回 false；不上报诊断，由调用方决定
 * 错误信息。 */
bool lang_parse_int(const char *text, int64_t *out);

/* 解析 MASM 数字字面量（ADR-0162）：默认十进制，后缀 H/Q/B/D/T/O
 * 指定十六/八/二/十/十进制；前导 0 不改变进制。非法字符、数位越界或
 * 超出 64 位范围时返回 false（不上报诊断）。 */
bool lang_parse_int_asm86(const char *text, int64_t *out);

/* 一元运算 + - ~ !。不会失败；op 由语法分析保证属于该闭集。 */
bool lang_eval_unary(const char *op, int64_t v, int64_t *out);

/* 二元运算（不含 && 与 ||：二者的短路求值由调用方在求值前控制）。
 * 除零、INT64_MIN / -1、移位位数不在 0..63 内或未知运算符时经 diag
 * 上报并返回 false。 */
bool lang_eval_binary(const char *file, int line, int col, const char *op, int64_t l, int64_t r,
                      int64_t *out);

#endif /* TATUM_LANG_EVAL_H */
