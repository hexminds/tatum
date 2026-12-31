/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef TATUM_EXPR_H
#define TATUM_EXPR_H

#include "lexer.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* 计算 [begin,end) 区间的 int64 表达式。成功返回 true 并写 *out。
 * 调用前宏必须已展开；残留的裸标识符视为错误。
 * 语义：int64 有符号、类 C 运算符全集、回绕算术（无 UB）。 */
bool expr_eval(const TokVec *tv, size_t begin, size_t end, int64_t *out, const char *file);

/* 单引号字符常量解码后的字节数（1..8）；非法或不是单引号常量时返回 0。
 * 转义口径与 expr_eval 的求值路径同一份实现（ADR-0068 D9），供 %assign
 * 的 PP027 判据使用（只有 ≥2 字节才是「当数值用会丢字节」）。 */
size_t expr_charconst_nbytes(const char *text);

#endif /* TATUM_EXPR_H */
