/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "test.h"

#include "strutil.h"

#include <stdlib.h>

static void run_tests(void) {
    /* SBuf 基本操作 */
    SBuf b;
    sbuf_init(&b);
    CHECK(b.len == 0);
    sbuf_puts(&b, "hello");
    CHECK_STR(b.data, "hello");
    sbuf_putc(&b, ' ');
    sbuf_puts(&b, "world");
    CHECK_STR(b.data, "hello world");
    sbuf_printf(&b, " %d", 42);
    CHECK_STR(b.data, "hello world 42");
    CHECK(b.len == 14);

    /* 大量追加触发扩容 */
    for (int i = 0; i < 1000; i++) {
        sbuf_putc(&b, 'x');
    }
    CHECK(b.len == 1014);

    /* steal 后缓冲区复位 */
    char *s = sbuf_steal(&b);
    CHECK(b.data == NULL && b.len == 0);
    CHECK(s[0] == 'h');
    free(s);

    /* 空缓冲区 steal 也返回可释放字符串 */
    SBuf e;
    sbuf_init(&e);
    char *es = sbuf_steal(&e);
    CHECK_STR(es, "");
    free(es);

    /* str_dup / str_dup_n */
    char *d = str_dup("abc");
    CHECK_STR(d, "abc");
    free(d);
    char *dn = str_dup_n("abcdef", 3);
    CHECK_STR(dn, "abc");
    free(dn);

    /* str_trim_dup */
    char *t = str_trim_dup("  \t hi there \t ");
    CHECK_STR(t, "hi there");
    free(t);
    char *t2 = str_trim_dup("   ");
    CHECK_STR(t2, "");
    free(t2);

    /* str_lower_dup */
    char *l = str_lower_dup("AbC_dEf09");
    CHECK_STR(l, "abc_def09");
    free(l);

    sbuf_free(&b);
}

TEST_MAIN()
