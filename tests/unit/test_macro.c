/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "test.h"

#include "macro.h"

static void run_tests(void) {
    MacroStore *ms = ms_new();

    /* 基本定义与查找 */
    Macro *m = macro_new("foo", MK_LAZY, false, 0);
    CHECK(ms_put(ms, m) == false); /* 首次定义不替换 */
    const Macro *f = ms_find(ms, "foo");
    CHECK(f != NULL);
    CHECK(f->kind == MK_LAZY);
    CHECK(ms_find(ms, "bar") == NULL);

    /* 大小写敏感：Foo 找不到 foo */
    CHECK(ms_find(ms, "Foo") == NULL);
    CHECK(ms_find_icase(ms, "Foo") == NULL); /* foo 非 i 变体 */

    /* i 变体存小写键，不敏感查找命中 */
    Macro *im = macro_new("InSen", MK_LAZY, true, 0);
    CHECK_STR(im->name, "insen");
    ms_put(ms, im);
    CHECK(ms_find(ms, "insen") != NULL);
    CHECK(ms_find_icase(ms, "INSEN") != NULL);
    CHECK(ms_find_icase(ms, "InSeN") != NULL);

    /* 超长名字：小写化走堆缓冲路径 */
    char longname[200];
    for (int i = 0; i < 199; i++) {
        longname[i] = (char)('A' + (i % 26));
    }
    longname[199] = '\0';
    ms_put(ms, macro_new(longname, MK_LAZY, true, 0));
    CHECK(ms_find_icase(ms, longname) != NULL);

    /* 重定义返回 true（替换语义） */
    Macro *m2 = macro_new("foo", MK_NUM, false, 0);
    m2->value = 42;
    CHECK(ms_put(ms, m2) == true);
    f = ms_find(ms, "foo");
    CHECK(f->kind == MK_NUM);
    CHECK_I64(f->value, 42);

    /* 删除：精确优先，其次不敏感 */
    CHECK(ms_remove(ms, "foo") == true);
    CHECK(ms_find(ms, "foo") == NULL);
    CHECK(ms_remove(ms, "foo") == false);       /* 已删除 */
    CHECK(ms_remove(ms, "INSEN") == true);      /* 不敏感删除 */
    CHECK(ms_remove(ms, "insen") == false);

    /* 大量插入（哈希分布冒烟） */
    for (int i = 0; i < 2000; i++) {
        char name[32];
        snprintf(name, sizeof name, "macro_%d", i);
        ms_put(ms, macro_new(name, MK_LAZY, false, 0));
    }
    for (int i = 0; i < 2000; i++) {
        char name[32];
        snprintf(name, sizeof name, "macro_%d", i);
        CHECK(ms_find(ms, name) != NULL);
    }

    /* i 变体计数：删除最后一个 i 变体后不再走不敏感查找 */
    MacroStore *ms2 = ms_new();
    ms_put(ms2, macro_new("FOO", MK_LAZY, true, 0)); /* 存储键为 foo */
    CHECK(ms_find_icase(ms2, "foo") != NULL);
    CHECK(ms_remove(ms2, "FOO") == true);
    CHECK(ms_find_icase(ms2, "foo") == NULL);
    /* 同键覆盖为大小写敏感定义后计数同样归零 */
    ms_put(ms2, macro_new("FOO", MK_LAZY, true, 0));
    CHECK(ms_find_icase(ms2, "foo") != NULL);
    ms_put(ms2, macro_new("foo", MK_LAZY, false, 0));
    CHECK(ms_find_icase(ms2, "FOO") == NULL);
    ms_free(ms2);

    /* 多行宏重载：按参数范围共存、按实参个数选择 */
    MacroStore *mm = ms_new();
    Macro *a = macro_new("ov", MK_MULTI, false, 1);
    CHECK(ms_put_multi(mm, a, NULL, NULL) == MS_PUT_ADDED);
    Macro *b = macro_new("ov", MK_MULTI, false, 3);
    b->min_params = 2;
    b->max_params = 3;
    CHECK(ms_put_multi(mm, b, NULL, NULL) == MS_PUT_ADDED);

    int n = 0;
    CHECK(ms_find_multi_args(mm, "ov", 1, &n) == a);
    CHECK_I64(n, 2);
    CHECK(ms_find_multi_args(mm, "ov", 2, &n) == b);
    CHECK(ms_find_multi_args(mm, "ov", 3, &n) == b);
    CHECK(ms_find_multi_args(mm, "ov", 0, &n) == NULL);
    CHECK_I64(n, 2);
    CHECK(ms_find_multi_args(mm, "ov", 4, &n) == NULL);

    /* 同范围内重定义：替换旧定义并警告 */
    Macro *c = macro_new("ov", MK_MULTI, false, 1);
    CHECK(ms_put_multi(mm, c, NULL, NULL) == MS_PUT_REPLACED);
    CHECK(ms_find_multi_args(mm, "ov", 1, &n) == c);
    CHECK_I64(n, 2);

    /* 范围重叠：拒绝定义，返回冲突的已有范围 */
    Macro *d = macro_new("ov", MK_MULTI, false, 2);
    d->min_params = 1;
    d->max_params = 2;
    int cmin = 0;
    int cmax = 0;
    CHECK(ms_put_multi(mm, d, &cmin, &cmax) == MS_PUT_OVERLAP);
    CHECK_I64(cmin, 2); /* 已有定义 2-3 与 1-2 在 2 处重叠 */
    CHECK_I64(cmax, 3);
    macro_free(d);

    /* 同一名字的大小写敏感性必须一致 */
    Macro *e = macro_new("OV", MK_MULTI, true, 4);
    CHECK(ms_put_multi(mm, e, NULL, NULL) == MS_PUT_CASE_CONFLICT);
    macro_free(e);
    CHECK(ms_find_multi_args(mm, "ov", 4, &n) == NULL);
    CHECK_I64(n, 2);

    /* %unmacro：一次删除同名全部重载 */
    CHECK(ms_remove(mm, "ov") == true);
    CHECK(ms_find_multi_args(mm, "ov", 1, &n) == NULL);
    CHECK_I64(n, 0);
    ms_free(mm);

    /* i 变体多行宏：调用拼写不同也按实参个数命中 */
    MacroStore *mi = ms_new();
    Macro *iv = macro_new("IVar", MK_MULTI, true, 2);
    CHECK(ms_put_multi(mi, iv, NULL, NULL) == MS_PUT_ADDED);
    CHECK(ms_find_multi_args(mi, "ivar", 2, &n) == iv);
    CHECK(ms_find_multi_args(mi, "IVAR", 2, &n) == iv);
    CHECK(ms_find_multi_args(mi, "IVAR", 1, &n) == NULL);
    CHECK_I64(n, 1);
    ms_free(mi);

    ms_free(ms);
}

TEST_MAIN()
