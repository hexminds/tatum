/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* 新语言符号表（lang_symbol）单元测试：定义、查找、重复定义诊断。 */

#include "test.h"

#include "diag.h"
#include "lang_symbol.h"

#include <string.h>

static Diag g_diag;

static void quiet_sink(void *user, int level, const char *code,
                       const char *file, int line,
                       int col, const char *message) {
    (void)code;
    (void)user;
    (void)level;
    (void)file;
    (void)line;
    (void)col;
    (void)message;
}

static void run_tests(void) {
    LangSymtab tab;

    diag_init(&g_diag, quiet_sink, NULL);
    diag_bind(&g_diag);

    lang_symtab_init(&tab);

    /* 空表查找 */
    CHECK(lang_symtab_find(&tab, "missing") == NULL);

    /* 定义与查找 */
    diag_reset();
    CHECK(lang_symtab_define(&tab, "<test>", "start", 0, 0, 0, 1, 1));
    CHECK(lang_symtab_define(&tab, "<test>", "start.loop", 0, 0, 4, 2, 1));
    CHECK(lang_symtab_define(&tab, "<test>", "..@1.done", 1, 0x100, 8, 3, 1));

    const LangSymbol *s = lang_symtab_find(&tab, "start");
    CHECK(s != NULL);
    CHECK(s && s->section == 0);
    CHECK(s && s->base == 0);
    CHECK(s && s->offset == 0);
    CHECK(s && s->line == 1);

    s = lang_symtab_find(&tab, "start.loop");
    CHECK(s != NULL);
    CHECK(s && s->offset == 4);

    s = lang_symtab_find(&tab, "..@1.done");
    CHECK(s != NULL);
    CHECK(s && s->section == 1);
    CHECK(s && s->base == 0x100);
    CHECK(s && s->offset == 8);

    /* 大小写敏感 */
    CHECK(lang_symtab_find(&tab, "START") == NULL);

    /* 重复定义报错并保留原值 */
    diag_reset();
    CHECK(!lang_symtab_define(&tab, "<test>", "start", 0, 0, 9, 9, 9));
    CHECK(diag_error_count() == 1);
    s = lang_symtab_find(&tab, "start");
    CHECK(s && s->offset == 0);
    CHECK(s && s->line == 1);

    /* 批量定义（哈希散布） */
    diag_reset();
    for (int i = 0; i < 500; i++) {
        char name[32];
        snprintf(name, sizeof name, "sym_%d", i);
        CHECK(lang_symtab_define(&tab, "<test>", name, i % 3, (uint64_t)i,
                                 (uint64_t)(i * 2), 10 + i, 1));
    }
    for (int i = 0; i < 500; i++) {
        char name[32];
        snprintf(name, sizeof name, "sym_%d", i);
        s = lang_symtab_find(&tab, name);
        CHECK(s != NULL);
        CHECK(s && s->offset == (uint64_t)(i * 2));
    }

    /* 扩容后旧符号仍可查（ADR-0033 D1）：装载因子到 1 时桶数翻倍，
     * 重挂链必须保住全部节点，且重复定义检测不能因扩容而失效。 */
    diag_reset();
    for (int i = 0; i < 5000; i++) {
        char name[32];
        snprintf(name, sizeof name, "big_%d", i);
        CHECK(lang_symtab_define(&tab, "<test>", name, 0, 0, (uint64_t)i,
                                 100, 1));
    }
    CHECK(tab.nbuckets > 1024);
    for (int i = 0; i < 5000; i += 137) {
        char name[32];
        snprintf(name, sizeof name, "big_%d", i);
        s = lang_symtab_find(&tab, name);
        CHECK(s && s->offset == (uint64_t)i);
    }
    /* 扩容前定义的早期符号同样要能查到 */
    s = lang_symtab_find(&tab, "sym_0");
    CHECK(s && s->offset == 0);
    s = lang_symtab_find(&tab, "sym_499");
    CHECK(s && s->offset == 998);
    /* 重复定义仍报错（扩容不改变查重语义） */
    diag_reset();
    CHECK(!lang_symtab_define(&tab, "<test>", "big_4096", 0, 0, 0, 200, 1));
    CHECK(diag_error_count() == 1);

    lang_symtab_free(&tab);
}

TEST_MAIN()
