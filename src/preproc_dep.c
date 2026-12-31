/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "preproc_internal.h"

/* preproc_dep.c: 依赖收集与 -M 输出。 */

/* 记录一个依赖路径：按字符串去重，保持首次出现顺序 */
void dep_add(PP *pp, const char *path) {
    for (size_t i = 0; i < pp->n_deps; i++) {
        if (strcmp(pp->deps[i], path) == 0) {
            return;
        }
    }
    if (pp->n_deps == pp->cap_deps) {
        size_t ncap = pp->cap_deps ? pp->cap_deps * 2 : 8;
        char **nd = (char **)realloc(pp->deps, ncap * sizeof(char *));
        if (!nd) {
            diag_oom();
        }
        pp->deps = nd;
        pp->cap_deps = ncap;
    }
    pp->deps[pp->n_deps++] = str_dup(path);
}

/* ================================================================
 * 公共入口
 * ================================================================ */

/* 将路径转写为 Make 规则中的安全形式：反斜杠统一为 '/'，空格、'#' 与
 * 非盘符的 ':' 加反斜杠转义，'$' 转义为 '$$'。 */
static void dep_escape(const char *path, SBuf *out) {
    for (size_t i = 0; path[i]; i++) {
        char c = path[i];
        switch (c) {
        case '\\':
            sbuf_putc(out, '/');
            break;
        case ' ':
            sbuf_puts(out, "\\ ");
            break;
        case '#':
            sbuf_puts(out, "\\#");
            break;
        case '$':
            sbuf_puts(out, "$$");
            break;
        case ':':
            /* 保留 Windows 盘符后的冒号（C:/...），其余冒号转义 */
            if (i == 1 &&
                ((path[0] >= 'A' && path[0] <= 'Z') || (path[0] >= 'a' && path[0] <= 'z'))) {
                sbuf_putc(out, ':');
            } else {
                sbuf_puts(out, "\\:");
            }
            break;
        default:
            sbuf_putc(out, c);
            break;
        }
    }
}

/* 无 -o 时由输入文件名推导依赖目标：取 basename，去掉最后一个扩展名
 * （不以 '.' 开头的部分），追加 ".o"。 */
char *dep_default_target(const char *input) {
    const char *base = input;
    for (const char *p = input; *p; p++) {
        if (*p == '/' || *p == '\\') {
            base = p + 1;
        }
    }
    const char *dot = strrchr(base, '.');
    size_t len = (dot && dot != base) ? (size_t)(dot - base) : strlen(base);
    SBuf b;
    sbuf_init(&b);
    sbuf_putn(&b, base, len);
    sbuf_puts(&b, ".o");
    return sbuf_steal(&b);
}

/* 生成一条 Make 依赖规则："target: dep1 dep2\n" */
void build_dep_rule(const PP *pp, const char *target, SBuf *out) {
    dep_escape(target, out);
    sbuf_putc(out, ':');
    for (size_t i = 0; i < pp->n_deps; i++) {
        sbuf_putc(out, ' ');
        dep_escape(pp->deps[i], out);
    }
    sbuf_putc(out, '\n');
}
