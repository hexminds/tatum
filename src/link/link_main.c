#include "link_internal.h"

#include "alloc.h"
#include "diag.h"
#include "opts.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef TATUM_VERSION
#define TATUM_VERSION "0.1.0"
#endif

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

static bool file_exists(const char *path) {
    FILE *f = fopen(path, "rb");
    if (f) {
        fclose(f);
        return true;
    }
    return false;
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

static bool has_dll_suffix(const char *s) {
    size_t n = strlen(s);
    return n >= 4 && (s[n - 4] == '.') &&
           (s[n - 3] == 'd' || s[n - 3] == 'D') &&
           (s[n - 2] == 'l' || s[n - 2] == 'L') &&
           (s[n - 1] == 'l' || s[n - 1] == 'L');
}

static char *join3(const char *a, const char *b, const char *c) {
    size_t n = strlen(a) + strlen(b) + strlen(c) + 1;
    char *out = (char *)tatum_xmalloc(n);
    snprintf(out, n, "%s%s%s", a, b, c);
    return out;
}

static char *resolve_dll(const StrList *paths, const char *name) {
    if (strchr(name, '/') || strchr(name, '\\') || has_dll_suffix(name)) {
        return file_exists(name) ? str_dup(name) : NULL;
    }
    for (size_t i = 0; i < paths->n; i++) {
        char *p = join3(paths->items[i], "/", name);
        char *q = join3(p, ".dll", "");
        bool ok = file_exists(p) || file_exists(q);
        free(p);
        if (ok) {
            char *res = file_exists(q)
                            ? q
                            : join3(paths->items[i], "/", name);
            free(q);
            return res;
        }
        free(q);
    }
    const char *root = getenv("SystemRoot");
    if (root && root[0]) {
        char *dir = join3(root, "/System32/", name);
        char *q = join3(dir, ".dll", "");
        bool ok = file_exists(dir) || file_exists(q);
        free(dir);
        if (ok) {
            if (file_exists(q)) {
                return q;
            }
            char *res = join3(root, "/System32/", name);
            free(q);
            return res;
        }
        free(q);
    }
    char *cur = join3(name, ".dll", "");
    if (file_exists(cur)) {
        return cur;
    }
    free(cur);
    return NULL;
}

static void usage(void) {
    printf("Usage: tatum-link [options] object...\n"
           "  -o <file>                 output executable\n"
           "  -e <symbol>               entry symbol\n"
           "  -l <name>                 import DLL (repeatable)\n"
           "  -L <dir>                  DLL search directory (repeatable)\n"
           "  --subsystem <name>        console (default) or windows\n"
           "  --image-base <address>    default 0x140000000\n"
           "  -h, --help                show this help\n"
           "  --version                 show version\n");
}

static bool parse_u64(const char *s, uint64_t *out) {
    char *end = NULL;
    unsigned long long v = strtoull(s, &end, 0);
    if (!s[0] || !end || *end != '\0') {
        return false;
    }
    *out = (uint64_t)v;
    return true;
}

int main(int argc, char **argv) {
    Diag d;
    diag_init(&d, NULL, NULL);
    Diag *prev = diag_bind(&d);

    static const OptSpec specs[] = {
        {"output", 'o', true},
        {"entry", 'e', true},
        {"library", 'l', true},
        {"libpath", 'L', true},
        {"subsystem", 0, true},
        {"image-base", 0, true},
        {"help", 'h', false},
        {"version", 0, false},
    };
    StrList inputs = {0}, libs = {0}, paths = {0};
    const char *output = NULL;
    const char *entry = NULL;
    uint64_t image_base = 0x140000000ull;
    uint16_t subsystem = 3;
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
            diag_error_c("LK009", "tatum-link", 0, "%s",
                         r.error ? r.error : "bad option");
            usage_error = true;
            break;
        }
        if (ev == OPT_OPERAND) {
            strlist_add(&inputs, r.operand);
            continue;
        }
        const char *name = r.name ? r.name : "";
        if (strcmp(name, "help") == 0) {
            usage();
            strlist_free(&inputs);
            strlist_free(&libs);
            strlist_free(&paths);
            diag_unbind(prev);
            return 0;
        }
        if (strcmp(name, "version") == 0) {
            printf("tatum-link %s\n", TATUM_VERSION);
            strlist_free(&inputs);
            strlist_free(&libs);
            strlist_free(&paths);
            diag_unbind(prev);
            return 0;
        }
        if (strcmp(name, "output") == 0) {
            output = r.arg;
        } else if (strcmp(name, "entry") == 0) {
            entry = r.arg;
        } else if (strcmp(name, "library") == 0) {
            strlist_add(&libs, r.arg);
        } else if (strcmp(name, "libpath") == 0) {
            strlist_add(&paths, r.arg);
        } else if (strcmp(name, "subsystem") == 0) {
            if (strcmp(r.arg, "console") == 0) {
                subsystem = 3;
            } else if (strcmp(r.arg, "windows") == 0) {
                subsystem = 2;
            } else {
                diag_error_c("LK009", "tatum-link", 0,
                             "unknown subsystem '%s'", r.arg);
                usage_error = true;
                break;
            }
        } else if (strcmp(name, "image-base") == 0) {
            if (!parse_u64(r.arg, &image_base)) {
                diag_error_c("LK009", "tatum-link", 0,
                             "invalid image base '%s'", r.arg);
                usage_error = true;
                break;
            }
        }
    }

    if (!usage_error) {
        if (!output) {
            diag_error_c("LK009", "tatum-link", 0, "missing -o output");
            usage_error = true;
        } else if (!entry) {
            diag_error_c("LK009", "tatum-link", 0, "missing -e entry symbol");
            usage_error = true;
        } else if (inputs.n == 0) {
            diag_error_c("LK001", "tatum-link", 0, "no input object files");
            usage_error = true;
        }
    }

    int rc = usage_error ? 2 : 0;
    if (!usage_error) {
        LinkImage img;
        link_image_init(&img, image_base);
        bool ok = true;
        for (size_t i = 0; ok && i < inputs.n; i++) {
            ok = link_coff_load_file(inputs.items[i], &img);
        }

        LinkDll *dlls = NULL;
        size_t n_dlls = 0;
        if (ok && libs.n > 0) {
            dlls = (LinkDll *)tatum_xmalloc(libs.n * sizeof *dlls);
            memset(dlls, 0, libs.n * sizeof *dlls);
            for (size_t i = 0; ok && i < libs.n; i++) {
                char *path = resolve_dll(&paths, libs.items[i]);
                if (!path) {
                    diag_error_c("LK006", libs.items[i], 0,
                                 "cannot find import DLL");
                    ok = false;
                    break;
                }
                const char *bn = base_name(path);
                char *dllname = str_dup(bn);
                if (!has_dll_suffix(dllname)) {
                    char *with = join3(dllname, ".dll", "");
                    free(dllname);
                    dllname = with;
                }
                ok = link_dll_load_file(path, dllname, &dlls[n_dlls]);
                free(dllname);
                free(path);
                if (ok) {
                    n_dlls++;
                }
            }
        }

        if (ok) {
            ok = link_imports_resolve(&img, dlls, n_dlls);
        }
        if (ok) {
            ok = link_layout(&img, entry);
        }
        if (ok) {
            ok = link_import_fixup(&img);
        }
        if (ok) {
            ok = link_relocs_apply(&img);
        }
        if (ok) {
            ok = link_pe_write_file(&img, subsystem, output);
        }
        for (size_t i = 0; i < n_dlls; i++) {
            link_dll_free(&dlls[i]);
        }
        free(dlls);
        link_image_free(&img);
        rc = ok ? 0 : 1;
    }

    strlist_free(&inputs);
    strlist_free(&libs);
    strlist_free(&paths);
    if (rc == 0 && diag_error_count() > 0) {
        rc = 1;
    }
    diag_unbind(prev);
    return rc;
}
