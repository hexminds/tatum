/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "nm_internal.h"

#include "alloc.h"
#include "compat.h"
#include "diag.h"
#include "opts.h"
#include "strutil.h"
#include "version.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

/* nm_main.c: tatum-nm 的命令行与退出码（ADR-0262 D3）。
 *
 *   tatum-nm [options] <file>...
 *   -S / --print-size      追加大小列
 *   -g / --extern-only     仅全局/外部符号
 *   -u / --undefined-only  仅未定义符号
 *   -n / --numeric-sort    按地址升序（未定义殿后）
 *
 * 退出码：0 成功、1 运行期失败、2 用法错误。 */

typedef struct {
    char **items;
    size_t n, cap;
} StrList;

static void strlist_add(StrList *l, const char *s) {
    if (l->n == l->cap) {
        size_t cap = l->cap ? l->cap * 2 : 8;
        l->items = (char **)tatum_xrealloc(l->items, cap * sizeof *l->items);
        l->cap = cap;
    }
    l->items[l->n++] = str_dup(s);
}

static void strlist_free(StrList *l) {
    for (size_t i = 0; i < l->n; i++) {
        free(l->items[i]);
    }
    free(l->items);
    memset(l, 0, sizeof *l);
}

static void usage(void) {
    tatum_print_version(stdout, "tatum-nm");
    printf("Usage: tatum-nm [options] <file>...\n"
           "  -S, --print-size        add a size column\n"
           "  -g, --extern-only       global/external symbols only\n"
           "  -u, --undefined-only    undefined symbols only\n"
           "  -n, --numeric-sort      sort by address\n"
           "  -h, --help              show this help\n"
           "      --version           show version\n");
}

static int nm_main_run(int argc, char **argv) {
    Diag d;
    diag_init(&d, NULL, NULL);
    Diag *prev = diag_bind(&d);

    static const OptSpec specs[] = {
        {"print-size", 'S', false},   {"extern-only", 'g', false}, {"undefined-only", 'u', false},
        {"numeric-sort", 'n', false}, {"help", 'h', false},        {"version", 0, false},
    };

    NmOpts opts = {0};
    StrList files = {0};
    bool usage_error = false;

    OptParser p;
    opt_parser_init(&p, argc, argv, specs, (int)(sizeof specs / sizeof specs[0]));
    OptResult r;
    for (;;) {
        OptEvent ev = opt_next(&p, &r);
        if (ev == OPT_END) {
            break;
        }
        if (ev == OPT_ERROR) {
            diag_error_c("NM001", "tatum-nm", 0, "%s", r.error ? r.error : "bad option");
            usage_error = true;
            break;
        }
        if (ev == OPT_OPERAND) {
            strlist_add(&files, r.operand);
            continue;
        }
        const char *name = r.name ? r.name : "";
        if (strcmp(name, "help") == 0) {
            usage();
            strlist_free(&files);
            diag_unbind(prev);
            return 0;
        }
        if (strcmp(name, "version") == 0) {
            tatum_print_version(stdout, "tatum-nm");
            strlist_free(&files);
            diag_unbind(prev);
            return 0;
        }
        if (strcmp(name, "print-size") == 0) {
            opts.print_size = true;
        } else if (strcmp(name, "extern-only") == 0) {
            opts.extern_only = true;
        } else if (strcmp(name, "undefined-only") == 0) {
            opts.undefined_only = true;
        } else if (strcmp(name, "numeric-sort") == 0) {
            opts.numeric_sort = true;
        }
    }

    bool ok = true;
    if (!usage_error && files.n == 0) {
        diag_error_c("NM001", "tatum-nm", 0, "no input file");
        usage_error = true;
    }
    if (!usage_error) {
        for (size_t i = 0; i < files.n; i++) {
            if (!nm_list_file(files.items[i], &opts, files.n > 1)) {
                ok = false;
            }
        }
    }

    int rc = usage_error ? 2 : (ok ? 0 : 1);
    strlist_free(&files);
    diag_unbind(prev);
    return rc;
}

int main(int argc, char **argv) {
#ifdef _WIN32
    /* 符号表按 GNU nm 逐字节对齐输出，标准输出须为二进制模式（防 \n → \r\n）。 */
    _setmode(_fileno(stdout), _O_BINARY);
#endif
    int n = 0;
    char **av = tatum_argv_utf8(argc, argv, &n);
    int rc = nm_main_run(n, av);
    tatum_argv_free(av);
    return rc;
}
