/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* 前端文本驻留池（lang_pool）单元测试。
 *
 * 覆盖内容去重（相同内容同一指针）、长度口径（含内嵌 NUL 与空串）、
 * arena 分块（跨块与超块长串）、哈希表扩容后仍全部可命中。
 * 所有权契约见 docs/design-text-pool.md（ADR-0037）。 */

#include "test.h"

#include "lang_pool.h"

#include <string.h>

static void test_intern_dedup(void) {
    LangPool *p = lang_pool_new();

    const char *a = lang_pool_intern(p, "mov", 3);
    const char *b = lang_pool_intern(p, "mov", 3);
    const char *c = lang_pool_intern(p, "add", 3);

    CHECK(a == b); /* 相同内容返回同一指针 */
    CHECK(a != c);
    CHECK_STR(a, "mov");
    CHECK_STR(c, "add");
    CHECK_I64(lang_pool_entries(p), 2);
    CHECK_I64(lang_pool_bytes(p), 6);

    /* 前缀相同的不同串不能混淆（长度参与比较） */
    const char *mo = lang_pool_intern(p, "mo", 2);
    const char *movv = lang_pool_intern(p, "movv", 4);
    CHECK(mo != a);
    CHECK(movv != a);
    CHECK(mo == lang_pool_intern(p, "mo", 2));
    CHECK(movv == lang_pool_intern(p, "movv", 4));
    CHECK_I64(lang_pool_entries(p), 4);

    lang_pool_free(p);
}

static void test_intern_length(void) {
    LangPool *p = lang_pool_new();

    /* 空串也驻留，且只有一个 */
    const char *e1 = lang_pool_intern(p, "", 0);
    const char *e2 = lang_pool_intern(p, "", 0);
    CHECK(e1 == e2);
    CHECK_STR(e1, "");

    /* 切片语义：只取前 n 字节，源串后面还有内容 */
    const char *x = lang_pool_intern(p, "nop\x01rest", 3);
    CHECK_STR(x, "nop");
    CHECK(x == lang_pool_intern(p, "nop", 3));

    /* 内嵌 NUL 按内容保留：与 "a" 不是同一个串 */
    const char *ab = lang_pool_intern(p, "a\0b", 3);
    const char *a = lang_pool_intern(p, "a", 1);
    CHECK(ab != a);
    CHECK(ab[0] == 'a' && ab[1] == '\0' && ab[2] == 'b');
    CHECK(ab == lang_pool_intern(p, "a\0b", 3));

    lang_pool_free(p);
}

static void test_block_boundary(void) {
    LangPool *p = lang_pool_new();
    char       buf[64];

    /* 反复驻留短串，跨过 8 KiB 块边界后早先的串仍然有效且去重命中 */
    const char *first = lang_pool_intern(p, "first", 5);
    for (int i = 0; i < 2000; i++) {
        int n = snprintf(buf, sizeof buf, "sym%04d", i);
        CHECK(lang_pool_intern(p, buf, (size_t)n) != NULL);
    }
    CHECK_STR(first, "first");
    CHECK(first == lang_pool_intern(p, "first", 5));

    /* 超过一个块的超长串（单独成块），内容完整 */
    char big[12000];
    memset(big, 'z', sizeof big);
    big[sizeof big - 1] = '\0';
    const char *b = lang_pool_intern(p, big, sizeof big - 1);
    CHECK(b != NULL);
    CHECK_I64(strlen(b), sizeof big - 1);
    CHECK(b[0] == 'z' && b[sizeof big - 2] == 'z');
    CHECK(b == lang_pool_intern(p, big, sizeof big - 1));

    /* 超长串之后短串仍正常 */
    CHECK(first == lang_pool_intern(p, "first", 5));

    lang_pool_free(p);
}

/* 装载因子 0.7 加倍：初始 256 槽，需约 180 项就翻倍；3000 项之后
 * 每条都必须仍能命中（扩容时指针不搬，重新查表拿到同一指针）。 */
static void test_rehash_hits(void) {
    enum { N = 3000 };
    LangPool *p = lang_pool_new();
    char      buf[32];
    const char *first[N];
    char        text[N][16];

    for (int i = 0; i < N; i++) {
        int n = snprintf(buf, sizeof buf, "name%04d", i);
        memcpy(text[i], buf, (size_t)n + 1);
        first[i] = lang_pool_intern(p, text[i], (size_t)n);
    }
    CHECK_I64(lang_pool_entries(p), N);

    int miss = 0;
    for (int i = 0; i < N; i++) {
        if (lang_pool_intern(p, text[i], strlen(text[i])) != first[i]) {
            miss++;
        }
    }
    CHECK_I64(miss, 0);

    lang_pool_free(p);
}

static void test_null_pool_stats(void) {
    /* 统计接口对 NULL 安全，便于失败路径上的调试输出 */
    CHECK_I64(lang_pool_entries(NULL), 0);
    CHECK_I64(lang_pool_bytes(NULL), 0);
    lang_pool_free(NULL);
}

static void run_tests(void) {
    test_intern_dedup();
    test_intern_length();
    test_block_boundary();
    test_rehash_hits();
    test_null_pool_stats();
}

TEST_MAIN()
