/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* UBSan report 模式的人工探针（ADR-0107 / TC-148），不进 CTest。
 *
 * 故意制造一个有符号溢出。接线正确时 stderr 应打印本文件里 `x = x + 1`
 * 那一行的确切行号与检查类型；退出码不属于 {0,1,2}。
 *
 * 用法见 docs/operations.md 的「UBSan report 模式」一节。 */
#include <limits.h>
#include <stdio.h>

int main(void) {
    volatile int x = INT_MAX;
    x = x + 1; /* 有符号溢出：UBSan report 应指向这一行 */
    printf("%d\n", x);
    return 0;
}
