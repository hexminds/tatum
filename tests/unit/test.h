/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* 极简单元测试框架：每个测试可执行文件为单一翻译单元 */
#ifndef TATUM_TEST_H
#define TATUM_TEST_H

#include <stdio.h>
#include <string.h>

/* 共享测试头中的助手函数只被部分翻译单元使用：带属性标记避免
 * AppleClang/GCC 的 -Wunused-function 误报，MSVC 无需属性。 */
#if defined(__GNUC__) || defined(__clang__)
#define TATUM_TEST_UNUSED __attribute__((unused))
#else
#define TATUM_TEST_UNUSED
#endif

static int g_checks = 0;
static int g_failures = 0;

#define CHECK(cond)                                                        \
    do {                                                                   \
        g_checks++;                                                        \
        if (!(cond)) {                                                     \
            g_failures++;                                                  \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__,        \
                    #cond);                                                \
        }                                                                  \
    } while (0)

#define CHECK_STR(got, want)                                               \
    do {                                                                   \
        g_checks++;                                                        \
        const char *sg_ = (got);                                           \
        const char *sw_ = (want);                                          \
        if (strcmp(sg_, sw_) != 0) {                                       \
            g_failures++;                                                  \
            fprintf(stderr, "FAIL %s:%d:\n  got:  \"%s\"\n  want: \"%s\"\n", \
                    __FILE__, __LINE__, sg_, sw_);                         \
        }                                                                  \
    } while (0)

#define CHECK_I64(got, want)                                               \
    do {                                                                   \
        g_checks++;                                                        \
        long long gg_ = (long long)(got);                                  \
        long long gw_ = (long long)(want);                                 \
        if (gg_ != gw_) {                                                  \
            g_failures++;                                                  \
            fprintf(stderr, "FAIL %s:%d: %lld != %lld\n", __FILE__,        \
                    __LINE__, gg_, gw_);                                   \
        }                                                                  \
    } while (0)

#define TEST_MAIN()                                                        \
    int main(void)                                                         \
    {                                                                      \
        run_tests();                                                       \
        if (g_failures) {                                                  \
            fprintf(stderr, "%d of %d checks failed\n", g_failures,        \
                    g_checks);                                             \
            return 1;                                                      \
        }                                                                  \
        printf("%d checks passed\n", g_checks);                            \
        return 0;                                                          \
    }

#endif /* TATUM_TEST_H */
