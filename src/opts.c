#include "opts.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

/* 写入解析器错误缓冲区 */
static void set_error(OptParser *p, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(p->errbuf, sizeof p->errbuf, fmt, ap);
    va_end(ap);
}

void opt_parser_init(OptParser *p, int argc, char **argv,
                     const OptSpec *specs, int n_specs) {
    memset(p, 0, sizeof *p);
    p->argc = argc;
    p->argv = argv;
    p->specs = specs;
    p->n_specs = n_specs;
    p->index = 1;
}

/* 短选项（可聚簇；带参选项取簇内剩余部分或下一个 argv） */
static OptEvent short_option(OptParser *p, OptResult *out) {
    char c = *p->cluster++;
    const OptSpec *s = NULL;
    for (int i = 0; i < p->n_specs; i++) {
        if (p->specs[i].short_name == c) {
            s = &p->specs[i];
            break;
        }
    }
    if (!s) {
        set_error(p, "invalid option -- '%c'", c);
        p->cluster = NULL;
        out->kind = OPT_ERROR;
        out->error = p->errbuf;
        return OPT_ERROR;
    }

    out->kind = OPT_OPTION;
    out->opt = c;
    out->name = s->name;
    if (!s->has_arg) {
        out->arg = NULL;
        return OPT_OPTION;
    }
    if (*p->cluster) { /* -oFILE / -DFOO=1 */
        out->arg = p->cluster;
        p->cluster = NULL;
        return OPT_OPTION;
    }
    p->cluster = NULL;
    if (p->index < p->argc) { /* -o FILE */
        out->arg = p->argv[p->index++];
        return OPT_OPTION;
    }
    set_error(p, "option requires an argument -- '%c'", c);
    out->kind = OPT_ERROR;
    out->error = p->errbuf;
    return OPT_ERROR;
}

/* 在长选项表中查找：精确匹配优先，否则唯一前缀匹配 */
static const OptSpec *match_long(const OptParser *p, const char *name,
                                 size_t name_len, int *n_candidates) {
    const OptSpec *exact = NULL;
    const OptSpec *prefix = NULL;
    int n_prefix = 0;

    for (int i = 0; i < p->n_specs; i++) {
        const OptSpec *s = &p->specs[i];
        if (!s->name) {
            continue;
        }
        size_t len = strlen(s->name);
        if (len == name_len && memcmp(s->name, name, name_len) == 0) {
            exact = s;
            break;
        }
        if (name_len < len && memcmp(s->name, name, name_len) == 0) {
            prefix = s;
            n_prefix++;
        }
    }
    *n_candidates = n_prefix;
    if (exact) {
        return exact;
    }
    return n_prefix == 1 ? prefix : NULL;
}

/* 长选项：--name / --name=value / --name value / 唯一前缀缩写 */
static OptEvent long_option(OptParser *p, const char *body, OptResult *out) {
    size_t name_len = 0;
    while (body[name_len] && body[name_len] != '=') {
        name_len++;
    }
    bool has_value = body[name_len] == '=';
    const char *value = has_value ? body + name_len + 1 : NULL;

    int n_candidates = 0;
    const OptSpec *s =
        name_len ? match_long(p, body, name_len, &n_candidates) : NULL;

    if (!s) {
        if (n_candidates > 1) {
            int off = snprintf(p->errbuf, sizeof p->errbuf,
                               "option '--%.*s' is ambiguous; possibilities:",
                               (int)name_len, body);
            for (int i = 0; i < p->n_specs; i++) {
                const OptSpec *c = &p->specs[i];
                if (!c->name || strlen(c->name) <= name_len) {
                    continue;
                }
                if (memcmp(c->name, body, name_len) != 0) {
                    continue;
                }
                if (off < 0 || (size_t)off >= sizeof p->errbuf) {
                    break;
                }
                off += snprintf(p->errbuf + off,
                                sizeof p->errbuf - (size_t)off, " '--%s'",
                                c->name);
            }
        } else {
            set_error(p, "unrecognized option '--%s'", body);
        }
        out->kind = OPT_ERROR;
        out->error = p->errbuf;
        return OPT_ERROR;
    }

    if (!s->has_arg && has_value) {
        set_error(p, "option '--%s' doesn't allow an argument", s->name);
        out->kind = OPT_ERROR;
        out->error = p->errbuf;
        return OPT_ERROR;
    }

    out->kind = OPT_OPTION;
    out->opt = s->short_name;
    out->name = s->name;
    if (!s->has_arg) {
        out->arg = NULL;
        return OPT_OPTION;
    }
    if (has_value) {
        out->arg = value;
        return OPT_OPTION;
    }
    if (p->index < p->argc) {
        out->arg = p->argv[p->index++];
        return OPT_OPTION;
    }
    set_error(p, "option '--%s' requires an argument", s->name);
    out->kind = OPT_ERROR;
    out->error = p->errbuf;
    return OPT_ERROR;
}

OptEvent opt_next(OptParser *p, OptResult *out) {
    memset(out, 0, sizeof *out);

    for (;;) {
        if (p->cluster && *p->cluster) {
            return short_option(p, out);
        }
        p->cluster = NULL;

        if (p->index >= p->argc) {
            out->kind = OPT_END;
            return OPT_END;
        }
        const char *arg = p->argv[p->index];

        if (!p->end_of_opts && strcmp(arg, "--") == 0) {
            p->end_of_opts = true;
            p->index++;
            continue;
        }
        if (!p->end_of_opts && arg[0] == '-' && arg[1] == '-') {
            p->index++;
            return long_option(p, arg + 2, out);
        }
        if (!p->end_of_opts && arg[0] == '-' && arg[1]) {
            p->cluster = arg + 1;
            p->index++;
            continue;
        }
        /* 位置参数；单独的 "-" 也走这里，表示标准输入 */
        p->index++;
        out->kind = OPT_OPERAND;
        out->operand = arg;
        return OPT_OPERAND;
    }
}
