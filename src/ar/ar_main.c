/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "ar_internal.h"

#include "alloc.h"
#include "diag.h"
#include "opts.h"
#include "outfile.h"
#include "strutil.h"
#include "version.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ar_main.c: tatum-ar 的子命令与退出码（ADR-0226 D2 / ADR-0227 D2 / ADR-0254 D2）。
 *
 *   r <archive> <object>...   归档不存在则创建；存在则合并（同名原位替换）
 *   q <archive> <object>...   追加成员；同名直接报错、绝不覆盖
 *   s <archive>               重扫成员符号并重建符号索引（ranlib）
 *   d <archive> <member>...   删除指定成员
 *   t <archive>               列出成员名
 *   x <archive> [member...]   提取成员到当前目录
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

static const char *base_name(const char *path) {
    const char *out = path;
    for (const char *p = path; *p; p++) {
        if (*p == '/' || *p == '\\') {
            out = p + 1;
        }
    }
    return out;
}

static bool read_file(const char *path, uint8_t **out, size_t *out_len) {
    FILE *f = fopen_utf8(path, "rb");
    if (!f) {
        return false;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return false;
    }
    long n = ftell(f);
    if (n < 0 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return false;
    }
    uint8_t *buf = (uint8_t *)tatum_xmalloc((size_t)n ? (size_t)n : 1);
    size_t got = fread(buf, 1, (size_t)n, f);
    fclose(f);
    if (got != (size_t)n) {
        free(buf);
        return false;
    }
    *out = buf;
    *out_len = (size_t)n;
    return true;
}

static bool file_exists(const char *path) {
    FILE *f = fopen_utf8(path, "rb");
    if (!f) {
        return false;
    }
    fclose(f);
    return true;
}

/* 归档会覆盖既有文件，先写同目录临时文件再原子替换；失败不破坏原归档
 * （ADR-0227 D5）。 */
static bool write_file(const char *path, const uint8_t *data, size_t len) {
    char *tmp = outfile_temp_path(path);
    FILE *f = fopen_utf8(tmp, "wb");
    if (!f) {
        diag_error_c("AR003", path, 0, "cannot open archive for writing");
        free(tmp);
        return false;
    }
    bool ok = true;
    if (len && fwrite(data, 1, len, f) != len) {
        diag_error_c("AR003", path, 0, "cannot write archive");
        ok = false;
    }
    if (fclose(f) != 0 && ok) {
        diag_error_c("AR003", path, 0, "cannot finish archive");
        ok = false;
    }
    if (ok && !outfile_commit(tmp, path)) {
        diag_error_c("AR003", path, 0, "cannot replace archive");
        ok = false;
    }
    if (!ok) {
        remove(tmp);
    }
    free(tmp);
    return ok;
}

static void members_free(ArMember *items, size_t n) {
    for (size_t i = 0; i < n; i++) {
        ar_member_free(&items[i]);
    }
    free(items);
}

static void members_reserve(ArMember **items, size_t *cap, size_t want) {
    if (want <= *cap) {
        return;
    }
    size_t next = *cap ? *cap : 8;
    while (next < want) {
        next *= 2;
    }
    *items = (ArMember *)tatum_xrealloc(*items, next * sizeof **items);
    *cap = next;
}

/* 归档条目深拷贝成待打包成员：name/data 由 ArMember 持有，符号按既有
 * OMF 规则重新扫描（ADR-0227 D3）。 */
static bool member_from_entry(const ArEntry *e, ArMember *m, ArKind *kind) {
    memset(m, 0, sizeof *m);
    m->name = str_dup(e->name);
    m->data = (uint8_t *)tatum_xmalloc(e->len ? e->len : 1);
    memcpy(m->data, e->data, e->len);
    m->len = e->len;
    if (!ar_member_scan(e->name, m, kind)) {
        ar_member_free(m);
        return false;
    }
    return true;
}

/* 读出既有归档的普通成员（忽略 `/` 与 `//`）。归档不存在时：`r` 允许
 * 从零创建，`d` 报 AR004。 */
static bool load_archive(const char *archive, bool must_exist, ArMember **items, size_t *n,
                         size_t *cap, ArKind *kind) {
    if (!file_exists(archive)) {
        if (!must_exist) {
            return true;
        }
        diag_error_c("AR004", archive, 0, "cannot open archive file");
        return false;
    }
    ArArchive a;
    if (!ar_lib_parse_file(archive, &a)) {
        return false;
    }
    members_reserve(items, cap, *n + a.n_entries);
    bool ok = true;
    for (size_t i = 0; i < a.n_entries; i++) {
        if (!member_from_entry(&a.entries[i], &(*items)[*n], kind)) {
            ok = false;
            break;
        }
        (*n)++;
    }
    if (ok && *kind == AR_KIND_NONE && a.gnu) {
        *kind = AR_KIND_ELF; /* 空 GNU 归档重建时保持 GNU 布局 */
    }
    if (ok && *kind == AR_KIND_NONE && a.bsd) {
        *kind = AR_KIND_MACHO; /* 空 Darwin/BSD 归档重建时保持 BSD 布局 */
    }
    ar_archive_free(&a);
    return ok;
}

static bool member_from_file(const char *path, ArMember *m, ArKind *kind) {
    memset(m, 0, sizeof *m);
    if (!read_file(path, &m->data, &m->len)) {
        diag_error_c("AR002", path, 0, "cannot read input object file");
        return false;
    }
    m->name = str_dup(base_name(path));
    if (!ar_member_name_safe(m->name)) {
        diag_error_c("AR007", path, 0, "input file name '%s' is not a safe archive member name",
                     m->name);
        ar_member_free(m);
        return false;
    }
    if (!ar_member_scan(path, m, kind)) {
        ar_member_free(m);
        return false;
    }
    return true;
}

static size_t member_index(const ArMember *members, size_t n, const char *name) {
    for (size_t i = 0; i < n; i++) {
        if (strcmp(members[i].name, name) == 0) {
            return i;
        }
    }
    return n;
}

/* `r`：归档不存在则创建，存在则合并；同名成员原位替换，新成员追加到
 * 末尾（ADR-0227 D3）。
 * `q`：同上，但同名成员直接报 AR005、绝不覆盖（ADR-0254 D3）。 */
static bool cmd_merge(const char *archive, const StrList *inputs, bool replace) {
    ArMember *members = NULL;
    size_t n = 0, cap = 0;
    ArKind kind = AR_KIND_NONE;
    bool ok = load_archive(archive, false, &members, &n, &cap, &kind);

    /* 合并按成员名替换，命令行内的同名 basename 必须先拒绝，否则会静默
     * 丢掉前一个输入。 */
    for (size_t i = 0; i < inputs->n && ok; i++) {
        for (size_t j = i + 1; j < inputs->n; j++) {
            if (strcmp(base_name(inputs->items[i]), base_name(inputs->items[j])) == 0) {
                diag_error_c("AR005", "tatum-ar", 0, "duplicate archive member name '%s'",
                             base_name(inputs->items[i]));
                ok = false;
                break;
            }
        }
    }

    for (size_t i = 0; i < inputs->n && ok; i++) {
        ArMember m;
        if (!member_from_file(inputs->items[i], &m, &kind)) {
            ok = false;
            break;
        }
        size_t hit = member_index(members, n, m.name);
        if (hit < n) {
            if (!replace) {
                diag_error_c("AR005", "tatum-ar", 0,
                             "archive already has member '%s' (use r to replace)", m.name);
                ar_member_free(&m);
                ok = false;
                break;
            }
            ar_member_free(&members[hit]);
            members[hit] = m;
        } else {
            members_reserve(&members, &cap, n + 1);
            members[n++] = m;
        }
    }

    uint8_t *out = NULL;
    size_t out_len = 0;
    if (ok) {
        ok = ar_lib_build(members, n, kind, &out, &out_len);
    }
    if (ok) {
        ok = write_file(archive, out, out_len);
    }
    free(out);
    members_free(members, n);
    return ok;
}

/* `s`：重扫成员符号并重建符号索引，原子写回（等价 ranlib；ADR-0254 D4）。
 * 不增删成员，归档必须已存在（AR004）。 */
static bool cmd_reindex(const char *archive) {
    ArMember *members = NULL;
    size_t n = 0, cap = 0;
    ArKind kind = AR_KIND_NONE;
    bool ok = load_archive(archive, true, &members, &n, &cap, &kind);

    uint8_t *out = NULL;
    size_t out_len = 0;
    if (ok) {
        ok = ar_lib_build(members, n, kind, &out, &out_len);
    }
    if (ok) {
        ok = write_file(archive, out, out_len);
    }
    free(out);
    members_free(members, n);
    return ok;
}

/* `d`：删除指定成员后按剩余成员原顺序重建；任一成员不存在则整批不写
 * （ADR-0227 D4）。 */
static bool cmd_delete(const char *archive, const StrList *wanted) {
    ArMember *members = NULL;
    size_t n = 0, cap = 0;
    ArKind kind = AR_KIND_NONE;
    bool ok = load_archive(archive, true, &members, &n, &cap, &kind);

    bool *drop = (bool *)tatum_xmalloc((n ? n : 1) * sizeof *drop);
    memset(drop, 0, (n ? n : 1) * sizeof *drop);

    for (size_t i = 0; i < wanted->n && ok; i++) {
        size_t hit = member_index(members, n, wanted->items[i]);
        if (hit == n) {
            diag_error_c("AR008", archive, 0, "archive has no member named '%s'", wanted->items[i]);
            ok = false;
        } else {
            drop[hit] = true;
        }
    }

    size_t keep = 0;
    if (ok) {
        for (size_t i = 0; i < n; i++) {
            if (drop[i]) {
                ar_member_free(&members[i]);
            } else {
                members[keep++] = members[i];
            }
        }
        n = keep;
    }

    uint8_t *out = NULL;
    size_t out_len = 0;
    if (ok) {
        ok = ar_lib_build(members, n, kind, &out, &out_len);
    }
    if (ok) {
        ok = write_file(archive, out, out_len);
    }
    free(out);
    free(drop);
    members_free(members, n);
    return ok;
}

static bool cmd_list(const char *archive) {
    ArArchive a;
    if (!ar_lib_parse_file(archive, &a)) {
        return false;
    }
    for (size_t i = 0; i < a.n_entries; i++) {
        printf("%s\n", a.entries[i].name);
    }
    ar_archive_free(&a);
    return true;
}

static bool cmd_extract(const char *archive, const StrList *wanted) {
    ArArchive a;
    if (!ar_lib_parse_file(archive, &a)) {
        return false;
    }
    bool ok = true;
    bool *used = (bool *)tatum_xmalloc((wanted->n ? wanted->n : 1) * sizeof *used);
    memset(used, 0, (wanted->n ? wanted->n : 1) * sizeof *used);

    for (size_t i = 0; i < a.n_entries && ok; i++) {
        const ArEntry *e = &a.entries[i];
        bool take = wanted->n == 0;
        for (size_t j = 0; j < wanted->n; j++) {
            if (strcmp(wanted->items[j], e->name) == 0) {
                take = true;
                used[j] = true;
            }
        }
        if (!take) {
            continue;
        }
        if (!ar_member_name_safe(e->name)) {
            diag_error_c("AR007", archive, 0, "archive member name '%s' is not a safe file name",
                         e->name);
            ok = false;
            break;
        }
        FILE *f = fopen_utf8(e->name, "wb");
        if (!f) {
            diag_error_c("AR007", e->name, 0, "cannot create extracted file");
            ok = false;
            break;
        }
        bool wrote = e->len == 0 || fwrite(e->data, 1, e->len, f) == e->len;
        if (fclose(f) != 0 && wrote) {
            wrote = false;
        }
        if (!wrote) {
            diag_error_c("AR007", e->name, 0, "cannot write extracted file");
            ok = false;
        }
    }

    for (size_t j = 0; j < wanted->n && ok; j++) {
        if (!used[j]) {
            diag_error_c("AR008", archive, 0, "archive has no member named '%s'", wanted->items[j]);
            ok = false;
        }
    }
    free(used);
    ar_archive_free(&a);
    return ok;
}

static void usage(void) {
    tatum_print_version(stdout, "tatum-ar");
    printf("Usage: tatum-ar r <archive> <object>...\n"
           "       tatum-ar q <archive> <object>...\n"
           "       tatum-ar s <archive>\n"
           "       tatum-ar d <archive> <member>...\n"
           "       tatum-ar t <archive>\n"
           "       tatum-ar x <archive> [member...]\n"
           "  -h, --help                show this help\n"
           "  --version                 show version\n");
}

static int ar_main_run(int argc, char **argv) {
    Diag d;
    diag_init(&d, NULL, NULL);
    Diag *prev = diag_bind(&d);

    static const OptSpec specs[] = {
        {"help", 'h', false},
        {"version", 0, false},
    };
    StrList operands = {0};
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
            diag_error_c("AR001", "tatum-ar", 0, "%s", r.error ? r.error : "bad option");
            usage_error = true;
            break;
        }
        if (ev == OPT_OPERAND) {
            strlist_add(&operands, r.operand);
            continue;
        }
        const char *name = r.name ? r.name : "";
        if (strcmp(name, "help") == 0) {
            usage();
            strlist_free(&operands);
            diag_unbind(prev);
            return 0;
        }
        if (strcmp(name, "version") == 0) {
            tatum_print_version(stdout, "tatum-ar");
            strlist_free(&operands);
            diag_unbind(prev);
            return 0;
        }
    }

    bool ok = true;
    if (!usage_error) {
        if (operands.n < 2) {
            diag_error_c("AR001", "tatum-ar", 0, "expected a subcommand and an archive name");
            usage_error = true;
        }
    }
    if (!usage_error) {
        const char *cmd = operands.items[0];
        const char *archive = operands.items[1];
        if (strcmp(cmd, "r") == 0) {
            if (operands.n < 3) {
                diag_error_c("AR001", "tatum-ar", 0, "r requires at least one object file");
                usage_error = true;
            } else {
                StrList inputs = {0};
                for (size_t i = 2; i < operands.n; i++) {
                    strlist_add(&inputs, operands.items[i]);
                }
                ok = cmd_merge(archive, &inputs, true);
                strlist_free(&inputs);
            }
        } else if (strcmp(cmd, "q") == 0) {
            if (operands.n < 3) {
                diag_error_c("AR001", "tatum-ar", 0, "q requires at least one object file");
                usage_error = true;
            } else {
                StrList inputs = {0};
                for (size_t i = 2; i < operands.n; i++) {
                    strlist_add(&inputs, operands.items[i]);
                }
                ok = cmd_merge(archive, &inputs, false);
                strlist_free(&inputs);
            }
        } else if (strcmp(cmd, "s") == 0) {
            if (operands.n != 2) {
                diag_error_c("AR001", "tatum-ar", 0, "s takes exactly one archive");
                usage_error = true;
            } else {
                ok = cmd_reindex(archive);
            }
        } else if (strcmp(cmd, "d") == 0) {
            if (operands.n < 3) {
                diag_error_c("AR001", "tatum-ar", 0, "d requires at least one member name");
                usage_error = true;
            } else {
                StrList wanted = {0};
                for (size_t i = 2; i < operands.n; i++) {
                    strlist_add(&wanted, operands.items[i]);
                }
                ok = cmd_delete(archive, &wanted);
                strlist_free(&wanted);
            }
        } else if (strcmp(cmd, "t") == 0) {
            if (operands.n != 2) {
                diag_error_c("AR001", "tatum-ar", 0, "t takes exactly one archive");
                usage_error = true;
            } else {
                ok = cmd_list(archive);
            }
        } else if (strcmp(cmd, "x") == 0) {
            StrList wanted = {0};
            for (size_t i = 2; i < operands.n; i++) {
                strlist_add(&wanted, operands.items[i]);
            }
            ok = cmd_extract(archive, &wanted);
            strlist_free(&wanted);
        } else {
            diag_error_c("AR001", "tatum-ar", 0, "unknown subcommand '%s'", cmd);
            usage_error = true;
        }
    }

    int rc = usage_error ? 2 : (ok ? 0 : 1);
    strlist_free(&operands);
    diag_unbind(prev);
    return rc;
}

int main(int argc, char **argv) {
    int n = 0;
    char **av = tatum_argv_utf8(argc, argv, &n);
    int rc = ar_main_run(n, av);
    tatum_argv_free(av);
    return rc;
}
