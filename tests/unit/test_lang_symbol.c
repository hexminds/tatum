/* 新语言符号表（lang_symbol）单元测试：定义、查找、重复定义诊断。 */

#include "test.h"

#include "diag.h"
#include "lang_symbol.h"

#include <string.h>

static Diag g_diag;

static void quiet_sink(void *user, int level, const char *file, int line,
                       int col, const char *message) {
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

    lang_symtab_free(&tab);
}

TEST_MAIN()
