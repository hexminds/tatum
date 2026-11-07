#ifndef TATUM_EXPR_H
#define TATUM_EXPR_H

#include "lexer.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* 计算 [begin,end) 区间的 int64 表达式。成功返回 true 并写 *out。
 * 调用前宏必须已展开；残留的裸标识符视为错误。
 * 语义：int64 有符号、类 C 运算符全集、回绕算术（无 UB）。 */
bool expr_eval(const TokVec *tv, size_t begin, size_t end,
               int64_t *out, const char *file);

#endif /* TATUM_EXPR_H */
