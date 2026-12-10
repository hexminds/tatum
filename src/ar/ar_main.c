#include "ar_internal.h"

#include "alloc.h"
#include "diag.h"
#include "opts.h"
#include "strutil.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef TATUM_VERSION
#define TATUM_VERSION "0.1.0"
#endif

/* ar_main.c: tatum-ar 的子命令与退出码（ADR-0226 D2）。
 *
 *   r <archive> <object>...   从零重建归档
 *   t <archive>               列出成员名
 *   x <archive> [member...]   提取成员到当前目录
 *
 * 退出码：0 成功、1 运行期失败、2 用法错误。 */

typedef struct {
    char  **items;
    size_t  n, cap;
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
    FILE *f = fopen(path, "rb");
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

static bool write_file(const char *path, const uint8_t *data, size_t len) {
    FILE *f = fopen(path, "wb");
    if (!f) {
        diag_error_c("AR003", path, 0, "cannot open archive for writing");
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
    return ok;
}

static bool cmd_create(const char *archive, const StrList *inputs) {
    ArMember *members = (ArMember *)tatum_xmalloc(
        inputs->n * sizeof *members);
    memset(members, 0, inputs->n * sizeof *members);
    bool ok = true;
    for (size_t i = 0; i < inputs->n && ok; i++) {
        ArMember *m = &members[i];
        if (!read_file(inputs->items[i], &m->data, &m->len)) {
            diag_error_c("AR002", inputs->items[i], 0,
                         "cannot read input object file");
            ok = false;
            break;
        }
        m->name = str_dup(base_name(inputs->items[i]));
        if (!ar_member_name_safe(m->name)) {
            diag_error_c("AR007", inputs->items[i], 0,
                         "input file name '%s' is not a safe archive member name",
                         m->name);
            ok = false;
            break;
        }
        if (!ar_omf_scan(inputs->items[i], m)) {
            ok = false;
        }
    }

    uint8_t *out = NULL;
    size_t out_len = 0;
    if (ok) {
        ok = ar_lib_build(members, inputs->n, &out, &out_len);
    }
    if (ok) {
        ok = write_file(archive, out, out_len);
    }
    free(out);
    for (size_t i = 0; i < inputs->n; i++) {
        ar_member_free(&members[i]);
    }
    free(members);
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
    bool *used = (bool *)tatum_xmalloc(
        (wanted->n ? wanted->n : 1) * sizeof *used);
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
            diag_error_c("AR007", archive, 0,
                         "archive member name '%s' is not a safe file name",
                         e->name);
            ok = false;
            break;
        }
        FILE *f = fopen(e->name, "wb");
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
            diag_error_c("AR008", archive, 0,
                         "archive has no member named '%s'",
                         wanted->items[j]);
            ok = false;
        }
    }
    free(used);
    ar_archive_free(&a);
    return ok;
}

static void usage(void) {
    printf("Usage: tatum-ar r <archive> <object>...\n"
           "       tatum-ar t <archive>\n"
           "       tatum-ar x <archive> [member...]\n"
           "  -h, --help                show this help\n"
           "  --version                 show version\n");
}

int main(int argc, char **argv) {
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
    opt_parser_init(&p, argc, argv, specs,
                    (int)(sizeof specs / sizeof specs[0]));
    OptResult r;
    for (;;) {
        OptEvent ev = opt_next(&p, &r);
        if (ev == OPT_END) {
            break;
        }
        if (ev == OPT_ERROR) {
            diag_error_c("AR001", "tatum-ar", 0, "%s",
                         r.error ? r.error : "bad option");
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
            printf("tatum-ar %s\n", TATUM_VERSION);
            strlist_free(&operands);
            diag_unbind(prev);
            return 0;
        }
    }

    bool ok = true;
    if (!usage_error) {
        if (operands.n < 2) {
            diag_error_c("AR001", "tatum-ar", 0,
                         "expected a subcommand and an archive name");
            usage_error = true;
        }
    }
    if (!usage_error) {
        const char *cmd = operands.items[0];
        const char *archive = operands.items[1];
        if (strcmp(cmd, "r") == 0) {
            if (operands.n < 3) {
                diag_error_c("AR001", "tatum-ar", 0,
                             "r requires at least one object file");
                usage_error = true;
            } else {
                StrList inputs = {0};
                for (size_t i = 2; i < operands.n; i++) {
                    strlist_add(&inputs, operands.items[i]);
                }
                ok = cmd_create(archive, &inputs);
                strlist_free(&inputs);
            }
        } else if (strcmp(cmd, "t") == 0) {
            if (operands.n != 2) {
                diag_error_c("AR001", "tatum-ar", 0,
                             "t takes exactly one archive");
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
            diag_error_c("AR001", "tatum-ar", 0,
                         "unknown subcommand '%s'", cmd);
            usage_error = true;
        }
    }

    int rc = usage_error ? 2 : (ok ? 0 : 1);
    strlist_free(&operands);
    diag_unbind(prev);
    return rc;
}
