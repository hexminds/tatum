/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "test.h"

#include "opts.h"

static const OptSpec SPECS[] = {
    {"alpha", 'a', false},
    {"beta", 'b', false},
    {"output", 'o', true},
    {"input", 'i', true},
    {"include", 0, false},
    {"line-markers", 0, false},
};

#define N_SPECS ((int)(sizeof SPECS / sizeof SPECS[0]))

static void init(OptParser *p, char **argv, int argc) {
    opt_parser_init(p, argc, argv, SPECS, N_SPECS);
}

static void run_tests(void) {
    /* 短选项聚簇 + 粘连参数 + 长选项 '=' + 唯一前缀 + 排列 + "--" */
    {
        char *argv[] = {"tatum", "-ab", "-ovalue", "--line", "--out=o.txt",
                        "file", "-", "--", "-x", NULL};
        OptParser p;
        OptResult r;
        init(&p, argv, 9);

        CHECK(opt_next(&p, &r) == OPT_OPTION);
        CHECK(r.opt == 'a' && r.arg == NULL);
        CHECK(opt_next(&p, &r) == OPT_OPTION);
        CHECK(r.opt == 'b' && r.arg == NULL);
        CHECK(opt_next(&p, &r) == OPT_OPTION);
        CHECK(r.opt == 'o');
        CHECK_STR(r.arg, "value");
        CHECK(opt_next(&p, &r) == OPT_OPTION);
        CHECK(r.name != NULL && strcmp(r.name, "line-markers") == 0);
        CHECK(r.opt == 0);
        CHECK(opt_next(&p, &r) == OPT_OPTION);
        CHECK(r.opt == 'o');
        CHECK_STR(r.arg, "o.txt");
        /* 位置参数可出现在选项之间 */
        CHECK(opt_next(&p, &r) == OPT_OPERAND);
        CHECK_STR(r.operand, "file");
        CHECK(r.operand[0] == 'f');
        CHECK(opt_next(&p, &r) == OPT_OPERAND);
        CHECK_STR(r.operand, "-");
        /* "--" 之后一律是位置参数 */
        CHECK(opt_next(&p, &r) == OPT_OPERAND);
        CHECK_STR(r.operand, "-x");
        CHECK(opt_next(&p, &r) == OPT_END);
    }

    /* 分离参数：-o value / --output value */
    {
        char *argv[] = {"tatum", "-o", "a.txt", "--output", "b.txt", NULL};
        OptParser p;
        OptResult r;
        init(&p, argv, 5);
        CHECK(opt_next(&p, &r) == OPT_OPTION);
        CHECK_STR(r.arg, "a.txt");
        CHECK(opt_next(&p, &r) == OPT_OPTION);
        CHECK_STR(r.arg, "b.txt");
        CHECK(opt_next(&p, &r) == OPT_END);
    }

    /* 仅 "--" */
    {
        char *argv[] = {"tatum", "--", NULL};
        OptParser p;
        OptResult r;
        init(&p, argv, 2);
        CHECK(opt_next(&p, &r) == OPT_END);
    }

    /* 非法短选项 */
    {
        char *argv[] = {"tatum", "-x", NULL};
        OptParser p;
        OptResult r;
        init(&p, argv, 2);
        CHECK(opt_next(&p, &r) == OPT_ERROR);
        CHECK(strstr(r.error, "invalid option") != NULL);
    }

    /* 短选项缺参数 */
    {
        char *argv[] = {"tatum", "-o", NULL};
        OptParser p;
        OptResult r;
        init(&p, argv, 2);
        CHECK(opt_next(&p, &r) == OPT_ERROR);
        CHECK(strstr(r.error, "requires an argument") != NULL);
    }

    /* 未知长选项 */
    {
        char *argv[] = {"tatum", "--bogus", NULL};
        OptParser p;
        OptResult r;
        init(&p, argv, 2);
        CHECK(opt_next(&p, &r) == OPT_ERROR);
        CHECK(strstr(r.error, "unrecognized option") != NULL);
    }

    /* 长选项缺参数 */
    {
        char *argv[] = {"tatum", "--output", NULL};
        OptParser p;
        OptResult r;
        init(&p, argv, 2);
        CHECK(opt_next(&p, &r) == OPT_ERROR);
        CHECK(strstr(r.error, "requires an argument") != NULL);
    }

    /* 无参长选项不接受 '=' 参数 */
    {
        char *argv[] = {"tatum", "--alpha=1", NULL};
        OptParser p;
        OptResult r;
        init(&p, argv, 2);
        CHECK(opt_next(&p, &r) == OPT_ERROR);
        CHECK(strstr(r.error, "doesn't allow an argument") != NULL);
    }

    /* 歧义前缀：input / include 共享 "in" */
    {
        char *argv[] = {"tatum", "--in", NULL};
        OptParser p;
        OptResult r;
        init(&p, argv, 2);
        CHECK(opt_next(&p, &r) == OPT_ERROR);
        CHECK(strstr(r.error, "ambiguous") != NULL);
        CHECK(strstr(r.error, "--input") != NULL);
        CHECK(strstr(r.error, "--include") != NULL);
    }
}

TEST_MAIN()
