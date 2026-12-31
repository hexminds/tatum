/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "lang_doc.h"

#include "diag.h"

#include <stdlib.h>
#include <string.h>

typedef struct {
    const char *brief;
    const char *value_type;
    const char *return_type;
    const char *return_desc;
    const char *target;
    const char *author;
    const char *version;
    const char *since;
    const char *license;
    const char *copyright;
    const char *commit;
    const char *vcs_tag;
    const char *branch;
    const char *ci;
    const char *todo;
    const char *bug;
    const char *warning;
    const char *example;
    const char *repo;
    const char *url;
    const char *issue;
    const char *pr;
    const char *workflow;
    const char *job;
    LangDocParam *params;
    size_t n_params, cap_params;
    LangDocTag *tags;
    size_t n_tags, cap_tags;
} ParsedDoc;

static bool is_ws(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

static const char *skip_ws(const char *p) {
    while (*p && is_ws(*p)) {
        p++;
    }
    return p;
}

static const char *intern_n(LangPool *pool, const char *s, size_t n) {
    return lang_pool_intern(pool, s, n);
}

static const char *nz(const char *s) { return s ? s : ""; }

static void param_push(ParsedDoc *pd, LangDocParam p) {
    if (pd->n_params == pd->cap_params) {
        size_t nc = pd->cap_params ? pd->cap_params * 2 : 4;
        LangDocParam *nv = (LangDocParam *)realloc(pd->params, nc * sizeof(LangDocParam));
        if (!nv) {
            diag_oom();
        }
        pd->params = nv;
        pd->cap_params = nc;
    }
    pd->params[pd->n_params++] = p;
}

static void tag_push(ParsedDoc *pd, LangDocTag t) {
    if (pd->n_tags == pd->cap_tags) {
        size_t nc = pd->cap_tags ? pd->cap_tags * 2 : 4;
        LangDocTag *nv = (LangDocTag *)realloc(pd->tags, nc * sizeof(LangDocTag));
        if (!nv) {
            diag_oom();
        }
        pd->tags = nv;
        pd->cap_tags = nc;
    }
    pd->tags[pd->n_tags++] = t;
}

static void parse_param(ParsedDoc *pd, LangPool *pool, const char *rest) {
    const char *p = rest;
    LangDocParam param;

    while (*p && !is_ws(*p) && *p != ':') {
        p++;
    }
    param.name = intern_n(pool, rest, (size_t)(p - rest));
    param.cls = NULL;
    if (*p == ':') {
        const char *cs;
        p = skip_ws(p + 1);
        cs = p;
        while (*p && !is_ws(*p)) {
            p++;
        }
        if (p > cs) {
            param.cls = intern_n(pool, cs, (size_t)(p - cs));
        }
    }
    p = skip_ws(p);
    param.desc = intern_n(pool, p, strlen(p));
    param_push(pd, param);
}

static void parse_type_token(LangPool *pool, const char *rest, const char **type,
                             const char **desc) {
    const char *p = rest;
    while (*p && !is_ws(*p)) {
        p++;
    }
    if (p > rest) {
        *type = intern_n(pool, rest, (size_t)(p - rest));
    }
    *desc = intern_n(pool, skip_ws(p), strlen(skip_ws(p)));
}

static void parse_doc(ParsedDoc *pd, LangPool *pool, const LangDoc *doc) {
    SBuf plain;
    const char *p = doc->text;

    memset(pd, 0, sizeof(*pd));
    sbuf_init(&plain);
    while (*p) {
        const char *e = p;
        const char *line;
        while (*e && *e != '\n' && *e != '\r') {
            e++;
        }
        line = skip_ws(p);
        if (*line == '*') {
            line = skip_ws(line + 1);
        }
        /* skip_ws may cross the leading newline of a doc block; recompute the
         * end of the logical line after trimming. */
        e = line;
        while (*e && *e != '\n' && *e != '\r') {
            e++;
        }
        if (*line == '@') {
            const char *key_start = line + 1;
            const char *ke = key_start;
            const char *rest;
            char key[24];
            size_t kn;

            while (*ke && !is_ws(*ke)) {
                ke++;
            }
            kn = (size_t)(ke - key_start);
            if (kn >= sizeof(key)) {
                kn = sizeof(key) - 1;
            }
            memcpy(key, key_start, kn);
            key[kn] = '\0';
            {
                const char *ve = e;
                char *value;
                size_t vn;
                rest = ke;
                while (rest < e && is_ws(*rest)) {
                    rest++;
                }
                while (ve > rest && is_ws(ve[-1])) {
                    ve--;
                }
                vn = (size_t)(ve - rest);
                value = (char *)malloc(vn + 1);
                if (!value) {
                    diag_oom();
                }
                memcpy(value, rest, vn);
                value[vn] = '\0';
                if (strcmp(key, "brief") == 0) {
                    pd->brief = intern_n(pool, value, vn);
                } else if (strcmp(key, "param") == 0) {
                    parse_param(pd, pool, value);
                } else if (strcmp(key, "return") == 0) {
                    parse_type_token(pool, value, &pd->return_type, &pd->return_desc);
                } else if (strcmp(key, "type") == 0) {
                    parse_type_token(pool, value, &pd->value_type, &pd->return_desc);
                } else if (strcmp(key, "target") == 0) {
                    const char *te = value;
                    while (*te && !is_ws(*te)) {
                        te++;
                    }
                    pd->target = intern_n(pool, value, (size_t)(te - value));
                } else if (strcmp(key, "author") == 0) {
                    pd->author = intern_n(pool, value, vn);
                } else if (strcmp(key, "version") == 0) {
                    pd->version = intern_n(pool, value, vn);
                } else if (strcmp(key, "since") == 0) {
                    pd->since = intern_n(pool, value, vn);
                } else if (strcmp(key, "license") == 0) {
                    pd->license = intern_n(pool, value, vn);
                } else if (strcmp(key, "copyright") == 0) {
                    pd->copyright = intern_n(pool, value, vn);
                } else if (strcmp(key, "commit") == 0) {
                    pd->commit = intern_n(pool, value, vn);
                } else if (strcmp(key, "tag") == 0) {
                    pd->vcs_tag = intern_n(pool, value, vn);
                } else if (strcmp(key, "branch") == 0) {
                    pd->branch = intern_n(pool, value, vn);
                } else if (strcmp(key, "ci") == 0) {
                    pd->ci = intern_n(pool, value, vn);
                } else if (strcmp(key, "todo") == 0) {
                    pd->todo = intern_n(pool, value, vn);
                } else if (strcmp(key, "bug") == 0) {
                    pd->bug = intern_n(pool, value, vn);
                } else if (strcmp(key, "warning") == 0) {
                    pd->warning = intern_n(pool, value, vn);
                } else if (strcmp(key, "example") == 0) {
                    pd->example = intern_n(pool, value, vn);
                } else if (strcmp(key, "repo") == 0) {
                    pd->repo = intern_n(pool, value, vn);
                } else if (strcmp(key, "url") == 0) {
                    pd->url = intern_n(pool, value, vn);
                } else if (strcmp(key, "issue") == 0) {
                    pd->issue = intern_n(pool, value, vn);
                } else if (strcmp(key, "pr") == 0) {
                    pd->pr = intern_n(pool, value, vn);
                } else if (strcmp(key, "workflow") == 0) {
                    pd->workflow = intern_n(pool, value, vn);
                } else if (strcmp(key, "job") == 0) {
                    pd->job = intern_n(pool, value, vn);
                } else {
                    LangDocTag tag;
                    tag.key = intern_n(pool, key_start, (size_t)(ke - key_start));
                    tag.text = intern_n(pool, value, vn);
                    tag_push(pd, tag);
                }
                free(value);
            }
        } else if (*line) {
            if (plain.len) {
                sbuf_putc(&plain, ' ');
            }
            sbuf_putn(&plain, line, (size_t)(e - line));
        }
        p = *e ? e + 1 : e;
    }
    if (!pd->brief && plain.len) {
        pd->brief = intern_n(pool, plain.data, plain.len);
    }
    sbuf_free(&plain);
}

static void parsed_doc_free(ParsedDoc *pd) {
    free(pd->params);
    free(pd->tags);
}

static const char *class_name(LangParamClass cls) {
    switch (cls) {
    case LANG_PARAM_IDENT:
        return "ident";
    case LANG_PARAM_VALUE:
        return "value";
    case LANG_PARAM_STMT:
        return "stmt";
    case LANG_PARAM_REG:
        return "reg";
    case LANG_PARAM_MEM:
        return "mem";
    case LANG_PARAM_IMM:
        return "imm";
    case LANG_PARAM_TOKENS:
    default:
        return "tokens";
    }
}

static bool stmt_info(const LangStmt *s, LangDocItemKind *kind, const char **name,
                      LangParam **params, size_t *n_params) {
    *params = NULL;
    *n_params = 0;
    switch (s->kind) {
    case LANG_STMT_CONST:
    case LANG_STMT_VAR:
        *kind = s->kind == LANG_STMT_CONST ? LANG_DOC_CONST : LANG_DOC_VAR;
        *name = s->u.binding.name;
        return true;
    case LANG_STMT_EXPR_DEF:
        *kind = LANG_DOC_EXPR;
        *name = s->u.expr_def.name;
        *params = s->u.expr_def.params;
        *n_params = s->u.expr_def.n_params;
        return true;
    case LANG_STMT_MACRO_DEF:
        *kind = LANG_DOC_MACRO;
        *name = s->u.macro_def.name;
        *params = s->u.macro_def.params;
        *n_params = s->u.macro_def.n_params;
        return true;
    case LANG_STMT_STRUCT:
        *kind = LANG_DOC_STRUCT;
        *name = s->u.struct_decl.name;
        return true;
    case LANG_STMT_RAW:
        if (s->u.raw.n >= 2 && s->u.raw.v[0].kind == LANG_TOK_IDENT &&
            s->u.raw.v[1].kind == LANG_TOK_PUNCT && strcmp(s->u.raw.v[1].text, ":") == 0) {
            *kind = LANG_DOC_LABEL;
            *name = s->u.raw.v[0].text;
            return true;
        }
        return false;
    default:
        return false;
    }
}

static int find_target(const LangModule *m, const LangDoc *doc, const ParsedDoc *pd) {
    LangDocItemKind kind;
    const char *name;
    LangParam *params;
    size_t n_params;

    for (size_t i = 0; i < m->n; i++) {
        if (!stmt_info(m->v[i], &kind, &name, &params, &n_params)) {
            continue;
        }
        if (pd->target && strcmp(name, pd->target) == 0) {
            return (int)i;
        }
    }
    if (pd->target) {
        return -1;
    }
    for (size_t i = 0; i < m->n; i++) {
        if (m->v[i]->line <= doc->end_line) {
            continue;
        }
        if (stmt_info(m->v[i], &kind, &name, &params, &n_params)) {
            return (int)i;
        }
    }
    return -1;
}

static void validate_params(const char *module, const LangDoc *doc, const ParsedDoc *pd,
                            LangParam *declared, size_t n_declared) {
    for (size_t i = 0; i < pd->n_params; i++) {
        const LangDocParam *p = &pd->params[i];
        bool found = false;
        for (size_t j = 0; j < n_declared; j++) {
            if (strcmp(declared[j].name, p->name) != 0) {
                continue;
            }
            found = true;
            if (p->cls && !declared[j].variadic &&
                strcmp(p->cls, class_name(declared[j].cls)) != 0) {
                diag_warn_c_at("DC002", module, doc->line, doc->col,
                               "documented class '%s' of '%s' does not match declaration", p->cls,
                               p->name);
            }
            break;
        }
        if (!found) {
            diag_warn_c_at("DC002", module, doc->line, doc->col,
                           "documented parameter '%s' is not declared", p->name);
        }
    }
}

static void item_push(LangDocModel *model, LangDocItem item) {
    if (model->n == model->cap) {
        size_t nc = model->cap ? model->cap * 2 : 8;
        LangDocItem *nv = (LangDocItem *)realloc(model->v, nc * sizeof(LangDocItem));
        if (!nv) {
            diag_oom();
        }
        model->v = nv;
        model->cap = nc;
    }
    model->v[model->n++] = item;
}

bool lang_doc_build(const char *module, const LangDocVec *docs, const LangModule *m, LangPool *pool,
                    LangDocModel *out) {
    bool *used = docs->n ? (bool *)calloc(docs->n, sizeof(bool)) : NULL;

    {
        const char *base = module;
        for (const char *q = module; *q; q++) {
            if (*q == '/' || *q == '\\') {
                base = q + 1;
            }
        }
        out->module = intern_n(pool, base, strlen(base));
    }
    out->v = NULL;
    out->n = 0;
    out->cap = 0;
    out->pool = pool;

    for (size_t i = 0; i < docs->n; i++) {
        ParsedDoc pd;
        LangDocItemKind kind;
        const char *name;
        LangParam *declared;
        size_t n_declared;
        int idx;
        LangDocItem item;

        parse_doc(&pd, pool, &docs->v[i]);
        idx = find_target(m, &docs->v[i], &pd);
        if (idx < 0) {
            parsed_doc_free(&pd);
            continue;
        }
        if (!stmt_info(m->v[idx], &kind, &name, &declared, &n_declared)) {
            parsed_doc_free(&pd);
            continue;
        }
        validate_params(module, &docs->v[i], &pd, declared, n_declared);
        if (pd.return_type && kind != LANG_DOC_EXPR) {
            diag_warn_c_at("DC003", module, docs->v[i].line, docs->v[i].col,
                           "@return is only valid on #expr declarations");
            pd.return_type = NULL;
            pd.return_desc = NULL;
        }

        memset(&item, 0, sizeof(item));
        item.kind = kind;
        item.name = name;
        item.line = m->v[idx]->line;
        item.col = m->v[idx]->col;
        item.brief = pd.brief;
        item.value_type = pd.value_type;
        item.return_type = pd.return_type;
        item.return_desc = pd.return_desc;
        item.author = pd.author;
        item.version = pd.version;
        item.since = pd.since;
        item.license = pd.license;
        item.copyright = pd.copyright;
        item.commit = pd.commit;
        item.vcs_tag = pd.vcs_tag;
        item.branch = pd.branch;
        item.ci = pd.ci;
        item.todo = pd.todo;
        item.bug = pd.bug;
        item.warning = pd.warning;
        item.example = pd.example;
        item.repo = pd.repo;
        item.url = pd.url;
        item.issue = pd.issue;
        item.pr = pd.pr;
        item.workflow = pd.workflow;
        item.job = pd.job;
        item.params = pd.params;
        item.n_params = pd.n_params;
        item.tags = pd.tags;
        item.n_tags = pd.n_tags;
        if (kind == LANG_DOC_STRUCT) {
            /* Source field names/types only (ADR-0277 D2); offsets are layout-time values. */
            const LangStmt *st = m->v[idx];
            size_t n_fields = st->u.struct_decl.n_fields;
            if (n_fields > 0) {
                item.fields = (LangDocField *)malloc(n_fields * sizeof(*item.fields));
                if (!item.fields) {
                    diag_oom();
                }
                item.n_fields = n_fields;
                for (size_t j = 0; j < n_fields; j++) {
                    item.fields[j].name = st->u.struct_decl.fields[j].name;
                    item.fields[j].type = st->u.struct_decl.fields[j].type;
                }
            }
        }
        item_push(out, item);
        used[i] = true;
    }
    for (size_t i = 0; i < docs->n; i++) {
        if (!used[i]) {
            diag_warn_c_at("DC001", module, docs->v[i].line, docs->v[i].col,
                           "documentation comment is not attached to a declaration");
        }
    }
    free(used);
    return true;
}

void lang_doc_model_free(LangDocModel *model) {
    for (size_t i = 0; i < model->n; i++) {
        free(model->v[i].params);
        free(model->v[i].tags);
        free(model->v[i].fields);
    }
    free(model->v);
    model->v = NULL;
    model->n = 0;
    model->cap = 0;
}

static const char *kind_name(LangDocItemKind kind) {
    switch (kind) {
    case LANG_DOC_CONST:
        return "const";
    case LANG_DOC_VAR:
        return "var";
    case LANG_DOC_EXPR:
        return "expr";
    case LANG_DOC_MACRO:
        return "macro";
    case LANG_DOC_LABEL:
        return "label";
    case LANG_DOC_STRUCT:
        return "struct";
    case LANG_DOC_NOTE:
    default:
        return "note";
    }
}

static void json_string(SBuf *out, const char *s) {
    sbuf_putc(out, '"');
    for (const unsigned char *p = (const unsigned char *)nz(s); *p; p++) {
        switch (*p) {
        case '"':
            sbuf_puts(out, "\\\"");
            break;
        case '\\':
            sbuf_puts(out, "\\\\");
            break;
        case '\n':
            sbuf_puts(out, "\\n");
            break;
        case '\r':
            sbuf_puts(out, "\\r");
            break;
        case '\t':
            sbuf_puts(out, "\\t");
            break;
        default:
            sbuf_putc(out, (char)*p);
            break;
        }
    }
    sbuf_putc(out, '"');
}

static void json_nullable(SBuf *out, const char *s) {
    if (s) {
        json_string(out, s);
    } else {
        sbuf_puts(out, "null");
    }
}

void lang_doc_render_json(const LangDocModel *model, SBuf *out) {
    sbuf_puts(out, "{\n  \"module\": ");
    json_string(out, model->module);
    sbuf_puts(out, ",\n  \"items\": [\n");
    for (size_t i = 0; i < model->n; i++) {
        const LangDocItem *it = &model->v[i];
        sbuf_puts(out, "    {\n      \"kind\": ");
        json_string(out, kind_name(it->kind));
        sbuf_puts(out, ",\n      \"name\": ");
        json_string(out, it->name);
        sbuf_printf(out, ",\n      \"line\": %d,\n      \"col\": %d,\n      \"brief\": ", it->line,
                    it->col);
        json_nullable(out, it->brief);
        sbuf_puts(out, ",\n      \"value_type\": ");
        json_nullable(out, it->value_type);
        if (it->n_params == 0) {
            sbuf_puts(out, ",\n      \"params\": [],\n");
        } else {
            sbuf_puts(out, ",\n      \"params\": [\n");
            for (size_t j = 0; j < it->n_params; j++) {
                sbuf_puts(out, "        {\n          \"name\": ");
                json_string(out, it->params[j].name);
                sbuf_puts(out, ",\n          \"class\": ");
                json_nullable(out, it->params[j].cls);
                sbuf_puts(out, ",\n          \"desc\": ");
                json_string(out, it->params[j].desc);
                sbuf_puts(out, "\n        }");
                sbuf_puts(out, j + 1 < it->n_params ? ",\n" : "\n");
            }
            sbuf_puts(out, "      ],\n");
        }
        if (it->kind == LANG_DOC_STRUCT) {
            if (it->n_fields == 0) {
                sbuf_puts(out, "      \"fields\": [],\n");
            } else {
                sbuf_puts(out, "      \"fields\": [\n");
                for (size_t j = 0; j < it->n_fields; j++) {
                    sbuf_puts(out, "        {\n          \"name\": ");
                    json_string(out, it->fields[j].name);
                    sbuf_puts(out, ",\n          \"type\": ");
                    json_string(out, it->fields[j].type);
                    sbuf_puts(out, "\n        }");
                    sbuf_puts(out, j + 1 < it->n_fields ? ",\n" : "\n");
                }
                sbuf_puts(out, "      ],\n");
            }
        }
        sbuf_puts(out, "      \"return_type\": ");
        json_nullable(out, it->return_type);
        sbuf_puts(out, ",\n      \"author\": ");
        json_nullable(out, it->author);
        sbuf_puts(out, ",\n      \"version\": ");
        json_nullable(out, it->version);
        sbuf_puts(out, ",\n      \"since\": ");
        json_nullable(out, it->since);
        sbuf_puts(out, ",\n      \"license\": ");
        json_nullable(out, it->license);
        sbuf_puts(out, ",\n      \"copyright\": ");
        json_nullable(out, it->copyright);
        sbuf_puts(out, ",\n      \"commit\": ");
        json_nullable(out, it->commit);
        sbuf_puts(out, ",\n      \"tag\": ");
        json_nullable(out, it->vcs_tag);
        sbuf_puts(out, ",\n      \"branch\": ");
        json_nullable(out, it->branch);
        sbuf_puts(out, ",\n      \"ci\": ");
        json_nullable(out, it->ci);
        sbuf_puts(out, ",\n      \"todo\": ");
        json_nullable(out, it->todo);
        sbuf_puts(out, ",\n      \"bug\": ");
        json_nullable(out, it->bug);
        sbuf_puts(out, ",\n      \"warning\": ");
        json_nullable(out, it->warning);
        sbuf_puts(out, ",\n      \"example\": ");
        json_nullable(out, it->example);
        sbuf_puts(out, ",\n      \"repo\": ");
        json_nullable(out, it->repo);
        sbuf_puts(out, ",\n      \"url\": ");
        json_nullable(out, it->url);
        sbuf_puts(out, ",\n      \"issue\": ");
        json_nullable(out, it->issue);
        sbuf_puts(out, ",\n      \"pr\": ");
        json_nullable(out, it->pr);
        sbuf_puts(out, ",\n      \"workflow\": ");
        json_nullable(out, it->workflow);
        sbuf_puts(out, ",\n      \"job\": ");
        json_nullable(out, it->job);
        sbuf_puts(out, ",\n      \"tags\": ");
        if (it->n_tags == 0) {
            sbuf_puts(out, "[]\n");
        } else {
            sbuf_puts(out, "[\n");
            for (size_t j = 0; j < it->n_tags; j++) {
                sbuf_puts(out, "        {\n          \"key\": ");
                json_string(out, it->tags[j].key);
                sbuf_puts(out, ",\n          \"text\": ");
                json_string(out, it->tags[j].text);
                sbuf_puts(out, "\n        }");
                sbuf_puts(out, j + 1 < it->n_tags ? ",\n" : "\n");
            }
            sbuf_puts(out, "      ]\n");
        }
        sbuf_puts(out, i + 1 < model->n ? "    },\n" : "    }\n");
    }
    sbuf_puts(out, "  ]\n}\n");
}

static void title_tag(SBuf *out, const char *key) {
    if (*key) {
        sbuf_putc(out, (char)(*key >= 'a' && *key <= 'z' ? *key - 32 : *key));
        sbuf_puts(out, key + 1);
    }
}

void lang_doc_render_markdown(const LangDocModel *model, SBuf *out) {
    sbuf_printf(out, "# %s API\n\n", model->module);
    for (size_t i = 0; i < model->n; i++) {
        const LangDocItem *it = &model->v[i];
        sbuf_printf(out, "## %s (`%s`, %d:%d)\n\n", it->name, kind_name(it->kind), it->line,
                    it->col);
        if (it->brief) {
            sbuf_printf(out, "%s\n\n", it->brief);
        }
        if (it->value_type) {
            sbuf_printf(out, "- Type: %s\n", it->value_type);
        }
        if (it->n_params) {
            sbuf_puts(out, "- Parameters:\n");
            for (size_t j = 0; j < it->n_params; j++) {
                sbuf_printf(out, "  - `%s` (`%s`): %s\n", it->params[j].name, nz(it->params[j].cls),
                            it->params[j].desc);
            }
        }
        if (it->kind == LANG_DOC_STRUCT && it->n_fields) {
            sbuf_puts(out, "- Fields:\n");
            for (size_t j = 0; j < it->n_fields; j++) {
                sbuf_printf(out, "  - `%s` (`%s`)\n", it->fields[j].name, it->fields[j].type);
            }
        }
        if (it->return_type) {
            sbuf_printf(out, "- Returns: `%s` - %s\n", it->return_type, nz(it->return_desc));
        }
        if (it->author) {
            sbuf_printf(out, "- Author: %s\n", it->author);
        }
        if (it->version) {
            sbuf_printf(out, "- Version: %s\n", it->version);
        }
        if (it->since) {
            sbuf_printf(out, "- Since: %s\n", it->since);
        }
        if (it->license) {
            sbuf_printf(out, "- License: %s\n", it->license);
        }
        if (it->copyright) {
            sbuf_printf(out, "- Copyright: %s\n", it->copyright);
        }
        if (it->commit) {
            sbuf_printf(out, "- Commit: %s\n", it->commit);
        }
        if (it->vcs_tag) {
            sbuf_printf(out, "- Tag: %s\n", it->vcs_tag);
        }
        if (it->branch) {
            sbuf_printf(out, "- Branch: %s\n", it->branch);
        }
        if (it->ci) {
            sbuf_printf(out, "- CI: %s\n", it->ci);
        }
        if (it->todo) {
            sbuf_printf(out, "- Todo: %s\n", it->todo);
        }
        if (it->bug) {
            sbuf_printf(out, "- Bug: %s\n", it->bug);
        }
        if (it->warning) {
            sbuf_printf(out, "- Warning: %s\n", it->warning);
        }
        if (it->example) {
            sbuf_printf(out, "- Example: %s\n", it->example);
        }
        if (it->repo) {
            sbuf_printf(out, "- Repo: %s\n", it->repo);
        }
        if (it->url) {
            sbuf_printf(out, "- URL: %s\n", it->url);
        }
        if (it->issue) {
            sbuf_printf(out, "- Issue: %s\n", it->issue);
        }
        if (it->pr) {
            sbuf_printf(out, "- PR: %s\n", it->pr);
        }
        if (it->workflow) {
            sbuf_printf(out, "- Workflow: %s\n", it->workflow);
        }
        if (it->job) {
            sbuf_printf(out, "- Job: %s\n", it->job);
        }
        for (size_t j = 0; j < it->n_tags; j++) {
            sbuf_printf(out, "- ");
            title_tag(out, it->tags[j].key);
            sbuf_printf(out, ": %s\n", it->tags[j].text);
        }
        if (i + 1 < model->n) {
            sbuf_puts(out, "\n");
        }
    }
}

static void html_text(SBuf *out, const char *s) {
    for (const unsigned char *p = (const unsigned char *)nz(s); *p; p++) {
        switch (*p) {
        case '&':
            sbuf_puts(out, "&amp;");
            break;
        case '<':
            sbuf_puts(out, "&lt;");
            break;
        case '>':
            sbuf_puts(out, "&gt;");
            break;
        case '"':
            sbuf_puts(out, "&quot;");
            break;
        default:
            sbuf_putc(out, (char)*p);
            break;
        }
    }
}

static void html_label(SBuf *out, const char *label, const char *text) {
    sbuf_puts(out, "<div><strong>");
    sbuf_puts(out, label);
    sbuf_puts(out, "</strong>: ");
    html_text(out, text);
    sbuf_puts(out, "</div>\n");
}

void lang_doc_render_html(const LangDocModel *model, SBuf *out) {
    sbuf_puts(out, "<!DOCTYPE html>\n"
                   "<html lang=\"en\">\n"
                   "<head><meta charset=\"utf-8\"><title>");
    html_text(out, model->module);
    sbuf_puts(out, " API</title>\n<style>\n"
                   "table { border-collapse: collapse; width: 100%; }\n"
                   "th, td { border: 1px solid #ccc; padding: 6px 10px; "
                   "text-align: left; vertical-align: top; }\n"
                   "th { background: #f0f0f0; }\n"
                   "td ul { margin: 4px 0; padding-left: 18px; }\n"
                   "td div { margin: 2px 0; }\n"
                   "</style></head>\n<body>\n<h1>");
    html_text(out, model->module);
    sbuf_puts(out, " API</h1>\n<nav>");
    for (size_t i = 0; i < model->n; i++) {
        sbuf_printf(out, "<a href=\"#%s\">%s</a>", model->v[i].name, model->v[i].name);
        if (i + 1 < model->n) {
            sbuf_putc(out, ' ');
        }
    }
    sbuf_puts(out, "</nav>\n<table>\n<thead>\n"
                   "<tr><th>Name</th><th>Loc</th><th>Type</th><th>Description</th></tr>\n"
                   "</thead>\n<tbody>\n");
    for (size_t i = 0; i < model->n; i++) {
        const LangDocItem *it = &model->v[i];
        sbuf_printf(out, "<tr id=\"%s\">\n<td><code>", it->name);
        html_text(out, it->name);
        sbuf_puts(out, "</code><br><small>");
        html_text(out, kind_name(it->kind));
        sbuf_puts(out, "</small></td>\n");
        sbuf_printf(out, "<td>%d:%d</td>\n", it->line, it->col);
        sbuf_puts(out, "<td>");
        if (it->value_type) {
            html_text(out, it->value_type);
        } else {
            sbuf_puts(out, "&mdash;");
        }
        sbuf_puts(out, "</td>\n<td>");
        if (it->brief) {
            html_text(out, it->brief);
        }
        if (it->n_params) {
            sbuf_puts(out, "<ul>\n");
            for (size_t j = 0; j < it->n_params; j++) {
                sbuf_puts(out, "<li><code>");
                html_text(out, it->params[j].name);
                sbuf_puts(out, "</code> (<code>");
                html_text(out, nz(it->params[j].cls));
                sbuf_puts(out, "</code>): ");
                html_text(out, it->params[j].desc);
                sbuf_puts(out, "</li>\n");
            }
            sbuf_puts(out, "</ul>\n");
        }
        if (it->kind == LANG_DOC_STRUCT && it->n_fields) {
            sbuf_puts(out, "<ul>\n");
            for (size_t j = 0; j < it->n_fields; j++) {
                sbuf_puts(out, "<li><code>");
                html_text(out, it->fields[j].name);
                sbuf_puts(out, "</code> (<code>");
                html_text(out, it->fields[j].type);
                sbuf_puts(out, "</code>)</li>\n");
            }
            sbuf_puts(out, "</ul>\n");
        }
        if (it->return_type) {
            sbuf_puts(out, "<div><strong>Returns</strong>: <code>");
            html_text(out, it->return_type);
            sbuf_puts(out, "</code> - ");
            html_text(out, it->return_desc);
            sbuf_puts(out, "</div>\n");
        }
        if (it->author) {
            html_label(out, "Author", it->author);
        }
        if (it->version) {
            html_label(out, "Version", it->version);
        }
        if (it->since) {
            html_label(out, "Since", it->since);
        }
        if (it->license) {
            html_label(out, "License", it->license);
        }
        if (it->copyright) {
            html_label(out, "Copyright", it->copyright);
        }
        if (it->commit) {
            html_label(out, "Commit", it->commit);
        }
        if (it->vcs_tag) {
            html_label(out, "Tag", it->vcs_tag);
        }
        if (it->branch) {
            html_label(out, "Branch", it->branch);
        }
        if (it->ci) {
            html_label(out, "CI", it->ci);
        }
        if (it->todo) {
            html_label(out, "Todo", it->todo);
        }
        if (it->bug) {
            html_label(out, "Bug", it->bug);
        }
        if (it->warning) {
            html_label(out, "Warning", it->warning);
        }
        if (it->example) {
            html_label(out, "Example", it->example);
        }
        if (it->repo) {
            html_label(out, "Repo", it->repo);
        }
        if (it->url) {
            html_label(out, "URL", it->url);
        }
        if (it->issue) {
            html_label(out, "Issue", it->issue);
        }
        if (it->pr) {
            html_label(out, "PR", it->pr);
        }
        if (it->workflow) {
            html_label(out, "Workflow", it->workflow);
        }
        if (it->job) {
            html_label(out, "Job", it->job);
        }
        for (size_t j = 0; j < it->n_tags; j++) {
            sbuf_puts(out, "<div><strong>");
            title_tag(out, it->tags[j].key);
            sbuf_puts(out, "</strong>: ");
            html_text(out, it->tags[j].text);
            sbuf_puts(out, "</div>\n");
        }
        sbuf_puts(out, "</td>\n</tr>\n");
    }
    sbuf_puts(out, "</tbody>\n</table>\n</body>\n</html>\n");
}
