/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* objdump_main.c — command line, dispatch and exit codes of `tatum-objdump`
 * (ADR-0314 D2, TC-537).
 *
 *   tatum-objdump [options] <file>...
 *
 * Exit codes follow the toolchain contract: 0 success, 1 runtime failure,
 * 2 usage error. Output goes to stdout only; diagnostics go to stderr with
 * the `OD` prefix.
 */

#include "objtools/objdump_report.h"
#include "objtools/objld.h"
#include "objtools/tobj.h"

#include "alloc.h"
#include "compat.h"
#include "diag.h"
#include "opts.h"
#include "strutil.h"
#include "theme.h"
#include "version.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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
    tatum_print_version(stdout, "tatum-objdump");
    printf("Usage: tatum-objdump [options] <file>...\n"
           "  -d, --disassemble        disassemble executable sections (default)\n"
           "  -D, --disassemble-all    disassemble every section with contents\n"
           "  -h, --section-headers    section table\n"
           "  -x, --all-headers        file header, sections, symbols, relocations\n"
           "  -f, --file-headers       file header summary\n"
           "  -p, --private-headers    program headers / load commands / OMF records\n"
           "  -t, --syms               static symbol table\n"
           "  -T, --dynamic-syms       dynamic symbol table\n"
           "  -r, --reloc              static relocations\n"
           "  -R, --dynamic-reloc      dynamic relocations\n"
           "  -s, --full-contents      hex dump of section contents\n"
           "  -j, --section=<name>     restrict to the named section (repeatable)\n"
           "      --disassemble-section=<name>\n"
           "                           disassemble only the named section\n"
           "      --bits=16|32|64      decoding width for flat input\n"
           "      --base=<addr>        base address for flat input\n"
           "      --color=auto|always|never\n"
           "      --help               show this help\n"
           "      --version            show version\n");
}

/* ------------------------------------------------------------- archives */

typedef struct {
    const char *name;
    const uint8_t *data;
    size_t len;
} ObjMember;

static void object_diag_archive_malformed(const char *path) {
    diag_error_c("OD011", path, 0, "malformed archive");
}

static void archive_long_name(const uint8_t *data, size_t len, size_t field_len, char *out,
                              size_t cap) {
    size_t n = len < field_len ? len : field_len;
    while (n > 0 && (data[n - 1] == ' ' || data[n - 1] == 0)) {
        n--;
    }
    if (n >= cap) {
        n = cap - 1;
    }
    memcpy(out, data, n);
    out[n] = '\0';
}

static bool name_is_index(const char *name) {
    if (name[0] == '/') {
        return name[1] == '\0' || name[1] == '/' || (name[1] >= '0' && name[1] <= '9');
    }
    return strncmp(name, "__.SYMDEF", 9) == 0;
}

/* Walk a `!<arch>` file and call `fn` for every real member. The caller owns
 * the bytes, so members point into them. */
static bool archive_walk(const uint8_t *data, size_t len, const char *path,
                         bool (*fn)(void *ctx, const ObjMember *m), void *ctx) {
    if (len < 8 || memcmp(data, "!<arch>\n", 8) != 0) {
        return false;
    }
    char *long_names = NULL;
    size_t long_len = 0;
    size_t pos = 8;
    bool ok = true;
    while (pos + 60 <= len) {
        const uint8_t *hdr = data + pos;
        if (hdr[58] != '`' || hdr[59] != '\n') {
            object_diag_archive_malformed(path);
            ok = false;
            break;
        }
        char raw[17];
        archive_long_name(hdr, 16, 16, raw, sizeof raw);
        uint64_t size = 0;
        bool size_ok = true;
        for (size_t i = 0; i < 10; i++) {
            uint8_t c = hdr[48 + i];
            if (c == ' ') {
                continue;
            }
            if (c < '0' || c > '9') {
                size_ok = false;
                break;
            }
            size = size * 10 + (uint64_t)(c - '0');
        }
        if (!size_ok) {
            object_diag_archive_malformed(path);
            ok = false;
            break;
        }
        size_t body = pos + 60;
        if (size > len - body) {
            object_diag_archive_malformed(path);
            ok = false;
            break;
        }
        const uint8_t *payload = data + body;
        size_t payload_len = (size_t)size;
        const char *name = raw;
        char bsd_name[256];
        if (raw[0] == '/' && raw[1] == '/') {
            free(long_names);
            long_names = (char *)tatum_xmalloc(payload_len + 1);
            memcpy(long_names, payload, payload_len);
            long_names[payload_len] = '\0';
            long_len = payload_len;
            pos = body + payload_len + (payload_len & 1u);
            continue;
        }
        if (raw[0] == '/' && raw[1] >= '0' && raw[1] <= '9') {
            unsigned long off = strtoul(raw + 1, NULL, 10);
            if (long_names && off < long_len) {
                size_t lim = strcspn(long_names + off, "/\n");
                if (lim >= sizeof bsd_name) {
                    lim = sizeof bsd_name - 1;
                }
                memcpy(bsd_name, long_names + off, lim);
                bsd_name[lim] = '\0';
                name = bsd_name;
            }
        } else if (strncmp(raw, "#1/", 3) == 0) {
            unsigned long name_len = strtoul(raw + 3, NULL, 10);
            if (name_len < payload_len && name_len < sizeof bsd_name) {
                memcpy(bsd_name, payload, name_len);
                bsd_name[name_len] = '\0';
                name = bsd_name;
                payload += name_len;
                payload_len -= name_len;
            }
        }
        if (!name_is_index(raw)) {
            ObjMember m = {name, payload, payload_len};
            if (!fn(ctx, &m)) {
                ok = false;
                break;
            }
        }
        pos = body + (size_t)size + ((size_t)size & 1u);
    }
    if (ok && pos < len) {
        object_diag_archive_malformed(path);
        ok = false;
    }
    free(long_names);
    return ok;
}

/* ------------------------------------------------------------ per input */

typedef struct {
    const ObjDumpOptions *opt;
    const char *path;
    int errors;
} InputCtx;

static bool report_member(void *ctx, const ObjMember *m);

/* The loaders fill a three-digit suffix only (`objld.h`); map it to the
 * registered `OD` code and keep the level right (OD005 is a note). */
static void report_load_failure(const char *path, const TobjError *err) {
    const char *msg = err->message[0] ? err->message : "cannot read input";
    if (strcmp(err->code, "004") == 0) {
        diag_error_c("OD004", path, 0, "%s", msg);
    } else if (strcmp(err->code, "006") == 0) {
        diag_error_c("OD006", path, 0, "%s", msg);
    } else if (strcmp(err->code, "008") == 0) {
        diag_error_c("OD008", path, 0, "%s", msg);
    } else if (strcmp(err->code, "009") == 0) {
        diag_error_c("OD009", path, 0, "%s", msg);
    } else if (strcmp(err->code, "010") == 0) {
        diag_error_c("OD010", path, 0, "%s", msg);
    } else if (strcmp(err->code, "012") == 0) {
        diag_error_c("OD012", path, 0, "%s", msg);
    } else {
        diag_error_c("OD007", path, 0, "%s", msg);
    }
}

static int report_bytes(InputCtx *ctx, const uint8_t *data, size_t len, const char *name) {
    Tobj o;
    tobj_init(&o);
    o.raw = data;
    o.raw_len = len;
    TobjError err;
    memset(&err, 0, sizeof err);
    TobjFormat fmt = tobj_detect(data, len);
    if (fmt == TOBJ_FMT_BIN && ctx->opt->bits == 0 && !ctx->opt->base_given) {
        diag_note_c("OD005", name, 0, "unrecognized container format; reading as a flat binary");
    }
    if (!objld_load(data, len, name, &o, &err)) {
        report_load_failure(name, &err);
        tobj_free(&o);
        return 1;
    }
    if (o.fmt == TOBJ_FMT_BIN && ctx->opt->bits) {
        o.bits = ctx->opt->bits;
    }
    objdump_report(stdout, &o, name, ctx->opt);
    tobj_free(&o);
    return 0;
}

static bool report_member(void *ctx, const ObjMember *m) {
    InputCtx *c = (InputCtx *)ctx;
    objdump_member_banner(stdout, m->name);
    if (report_bytes(c, m->data, m->len, m->name) != 0) {
        c->errors++;
    }
    return true;
}

static int process_file(InputCtx *ctx, const char *path) {
    uint8_t *data = NULL;
    size_t len = 0;
    TobjError err;
    memset(&err, 0, sizeof err);
    if (!objld_read_file(path, &data, &len, &err)) {
        report_load_failure(path, &err);
        return 1;
    }
    int rc = 0;
    if (objld_is_archive(data, len)) {
        printf("In archive %s:\n", path);
        if (!archive_walk(data, len, path, report_member, ctx)) {
            rc = 1;
        }
    } else {
        rc = report_bytes(ctx, data, len, path);
    }
    free(data);
    return rc != 0 ? 1 : 0;
}

/* ------------------------------------------------------------------ main */

static bool parse_uint64(const char *s, uint64_t *out) {
    if (!s || !*s) {
        return false;
    }
    char *end = NULL;
    int base = 10;
    const char *p = s;
    if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
        base = 16;
        p += 2;
    }
    unsigned long long v = strtoull(p, &end, base);
    if (!end || *end) {
        return false;
    }
    *out = (uint64_t)v;
    return true;
}

static int objdump_main_run(int argc, char **argv) {
    Diag d;
    diag_init(&d, NULL, NULL);
    Diag *prev = diag_bind(&d);

    static const OptSpec specs[] = {
        {"disassemble", 'd', false},
        {"disassemble-all", 'D', false},
        {"section-headers", 'h', false},
        {"all-headers", 'x', false},
        {"file-headers", 'f', false},
        {"private-headers", 'p', false},
        {"syms", 't', false},
        {"dynamic-syms", 'T', false},
        {"reloc", 'r', false},
        {"dynamic-reloc", 'R', false},
        {"full-contents", 's', false},
        {"section", 'j', true},
        {"disassemble-section", 0, true},
        {"bits", 0, true},
        {"base", 0, true},
        {"color", 0, true},
        {"help", 0, false},
        {"version", 0, false},
    };

    ObjDumpOptions opt;
    memset(&opt, 0, sizeof opt);
    opt.color = TATUM_COLOR_AUTO;
    opt.disasm_section = NULL;

    StrList sections = {0};
    StrList files = {0};
    bool usage_error = false;
    bool show_help = false;
    bool show_version = false;

    OptParser p;
    opt_parser_init(&p, argc, argv, specs, (int)(sizeof specs / sizeof specs[0]));
    OptResult r;
    for (;;) {
        OptEvent ev = opt_next(&p, &r);
        if (ev == OPT_END) {
            break;
        }
        if (ev == OPT_ERROR) {
            diag_error_c("OD001", "tatum-objdump", 0, "%s", r.error ? r.error : "bad option");
            usage_error = true;
            break;
        }
        if (ev == OPT_OPERAND) {
            strlist_add(&files, r.operand);
            continue;
        }
        const char *name = r.name;
        if (r.opt == 'd' || (name && strcmp(name, "disassemble") == 0)) {
            opt.disassemble = true;
        } else if (r.opt == 'D' || (name && strcmp(name, "disassemble-all") == 0)) {
            opt.disassemble_all = true;
        } else if (r.opt == 'h' || (name && strcmp(name, "section-headers") == 0)) {
            opt.section_headers = true;
        } else if (r.opt == 'x' || (name && strcmp(name, "all-headers") == 0)) {
            opt.all_headers = true;
        } else if (r.opt == 'f' || (name && strcmp(name, "file-headers") == 0)) {
            opt.file_headers = true;
        } else if (r.opt == 'p' || (name && strcmp(name, "private-headers") == 0)) {
            opt.private_headers = true;
        } else if (r.opt == 't' || (name && strcmp(name, "syms") == 0)) {
            opt.syms = true;
        } else if (r.opt == 'T' || (name && strcmp(name, "dynamic-syms") == 0)) {
            opt.dynamic_syms = true;
        } else if (r.opt == 'r' || (name && strcmp(name, "reloc") == 0)) {
            opt.reloc = true;
        } else if (r.opt == 'R' || (name && strcmp(name, "dynamic-reloc") == 0)) {
            opt.dynamic_reloc = true;
        } else if (r.opt == 's' || (name && strcmp(name, "full-contents") == 0)) {
            opt.full_contents = true;
        } else if (name && strcmp(name, "section") == 0) {
            strlist_add(&sections, r.arg);
        } else if (name && strcmp(name, "disassemble-section") == 0) {
            opt.disasm_section = r.arg;
        } else if (name && strcmp(name, "bits") == 0) {
            if (!r.arg || (strcmp(r.arg, "16") != 0 && strcmp(r.arg, "32") != 0 &&
                           strcmp(r.arg, "64") != 0)) {
                diag_error_c("OD001", "tatum-objdump", 0, "--bits expects 16, 32 or 64");
                usage_error = true;
                break;
            }
            opt.bits = atoi(r.arg);
        } else if (name && strcmp(name, "base") == 0) {
            if (!parse_uint64(r.arg, &opt.base)) {
                diag_error_c("OD001", "tatum-objdump", 0, "--base expects a hexadecimal address");
                usage_error = true;
                break;
            }
            opt.base_given = true;
        } else if (name && strcmp(name, "color") == 0) {
            int mode = theme_mode_from_name(r.arg);
            if (mode < 0) {
                diag_error_c("OD001", "tatum-objdump", 0, "--color expects auto, always or never");
                usage_error = true;
                break;
            }
            opt.color = (TatumColorMode)mode;
        } else if (name && strcmp(name, "help") == 0) {
            show_help = true;
        } else if (name && strcmp(name, "version") == 0) {
            show_version = true;
        }
    }

    if (usage_error) {
        strlist_free(&sections);
        strlist_free(&files);
        diag_unbind(prev);
        return 2;
    }
    if (show_help) {
        usage();
        strlist_free(&sections);
        strlist_free(&files);
        diag_unbind(prev);
        return 0;
    }
    if (show_version) {
        tatum_print_version(stdout, "tatum-objdump");
        strlist_free(&sections);
        strlist_free(&files);
        diag_unbind(prev);
        return 0;
    }
    if (files.n == 0) {
        diag_error_c("OD002", "tatum-objdump", 0, "no input file given");
        usage();
        strlist_free(&sections);
        strlist_free(&files);
        diag_unbind(prev);
        return 2;
    }
    if (opt.disasm_section && opt.disassemble_all) {
        diag_error_c("OD003", "tatum-objdump", 0,
                     "--disassemble-section and --disassemble-all are exclusive");
        strlist_free(&sections);
        strlist_free(&files);
        diag_unbind(prev);
        return 2;
    }
    if (!objdump_wants_anything(&opt)) {
        opt.disassemble = true;
    }

    opt.sections = (const char *const *)sections.items;
    opt.n_sections = sections.n;

    InputCtx ctx;
    ctx.opt = &opt;
    int errors = 0;
    for (size_t i = 0; i < files.n; i++) {
        ctx.path = files.items[i];
        ctx.errors = 0;
        errors += process_file(&ctx, files.items[i]);
    }

    strlist_free(&sections);
    strlist_free(&files);
    diag_unbind(prev);
    return errors ? 1 : 0;
}

int main(int argc, char **argv) {
    int utf8_argc = 0;
    char **utf8_argv = tatum_argv_utf8(argc, argv, &utf8_argc);
    int rc = objdump_main_run(utf8_argc, utf8_argv);
    tatum_argv_free(utf8_argv);
    return rc;
}
