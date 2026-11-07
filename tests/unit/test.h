/* 极简单元测试框架：每个测试可执行文件为单一翻译单元 */
#ifndef TATUM_TEST_H
#define TATUM_TEST_H

#include <stdio.h>
#include <string.h>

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
