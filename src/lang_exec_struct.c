/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "lang_exec_internal.h"

#include "alloc.h"

/* lang_exec_struct.c: compile-time layout engine for native #struct (ADR-0276 D2).
 *
 * Layout rules (C-style, aligned with MASM STRUCT):
 *   - A field sits at the smallest offset >= the current offset that is a multiple
 *     of the field's alignment;
 *   - a built-in width aligns to its own size; a nested struct aligns to its alignment;
 *   - the struct alignment is the maximum field alignment; packed removes inter-field
 *     padding and sets the struct alignment to 1;
 *   - align(N) raises the struct alignment to N (fields with larger alignment still
 *     place at their own alignment), so struct align = max(N, natural align);
 *   - size = current offset rounded up to a multiple of the struct alignment.
 *
 * Layout is computed once at definition time and flattened into ordinary constants
 * ("Name.field", "Name.__size__", "Name.__align__", plus full nested paths such as
 * "Name.field.Inner.g" for nested structs), so use sites never walk a path.
 */

/* Built-in width table: name (case-insensitive) -> byte size; alignment equals size. */
static const struct {
    const char *name;
    int64_t size;
} BUILTIN_WIDTHS[] = {
    {"byte", 1}, {"word", 2}, {"dword", 4}, {"qword", 8}, {"tword", 10}, {"oword", 16},
};

static bool builtin_width(const char *type, int64_t *size) {
    for (size_t i = 0; i < sizeof BUILTIN_WIDTHS / sizeof BUILTIN_WIDTHS[0]; i++) {
        if (strcasecmp(type, BUILTIN_WIDTHS[i].name) == 0) {
            *size = BUILTIN_WIDTHS[i].size;
            return true;
        }
    }
    return false;
}

static int64_t round_up(int64_t v, int64_t a) {
    int64_t rem = v % a;
    return rem ? v + (a - rem) : v;
}

LangStructInfo *struct_find(const Exec *ex, const char *name) {
    for (LangStructInfo *n = ex->structs; n; n = n->next) {
        if (strcmp(n->name, name) == 0) {
            return n;
        }
    }
    return NULL;
}

void exec_struct_free(Exec *ex) {
    LangStructInfo *n = ex->structs;

    while (n) {
        LangStructInfo *next = n->next;
        free(n->offsets);
        free(n);
        n = next;
    }
    ex->structs = NULL;
}

void exec_qualified_key(SBuf *out, const char **parts, size_t n_parts) {
    for (size_t i = 0; i < n_parts; i++) {
        if (i) {
            sbuf_putc(out, '.');
        }
        sbuf_puts(out, parts[i]);
    }
}

/* Resolve a field type: built-in width or already-defined struct. When sub is
 * non-NULL, *sub receives the referenced nested struct (for full-path binding). */
static bool field_type(Exec *ex, const char *type, int64_t *size, int64_t *align,
                       const LangStructInfo **sub, int line, int col) {
    int64_t w = 0;

    if (builtin_width(type, &w)) {
        *size = w;
        *align = w;
        *sub = NULL;
        return true;
    }
    LangStructInfo *info = struct_find(ex, type);
    if (!info) {
        return exec_fail(ex, line, col, "EX077", "unknown field type '%s'", type);
    }
    if (!info->complete) {
        return exec_fail(ex, line, col, "EX079", "struct '%s' contains itself", type);
    }
    *size = info->size;
    *align = info->align;
    *sub = info;
    return true;
}

/* Compute field offsets. offsets is caller-allocated (n_fields elements).
 * align_value is the align(N) value (0 when absent); out_align is the struct alignment. */
static bool struct_layout(Exec *ex, const LangStmt *def, int64_t align_value, int64_t *offsets,
                          int64_t *out_align, int64_t *out_size, int line, int col) {
    const LangStructField *fields = def->u.struct_decl.fields;
    size_t n = def->u.struct_decl.n_fields;
    bool packed = def->u.struct_decl.packed;
    int64_t offset = 0;
    int64_t salign = 1; /* an empty struct has alignment 1 */

    for (size_t i = 0; i < n; i++) {
        int64_t size = 0, align = 0;
        const LangStructInfo *sub = NULL;

        if (!field_type(ex, fields[i].type, &size, &align, &sub, line, col)) {
            return false;
        }
        offsets[i] = packed ? offset : round_up(offset, align);
        offset = offsets[i] + size;
        if (!packed && align > salign) {
            salign = align;
        }
    }
    if (align_value > salign) {
        salign = align_value;
    }
    *out_align = salign;
    *out_size = round_up(offset, salign);
    return true;
}

/* Flatten and bind struct field paths into scope. prefix is the path prefix of S
 * (the struct name at top level); base is S's offset from the outermost struct start. */
static bool struct_bind_fields(Exec *ex, Scope *scope, const char *prefix,
                               const LangStructInfo *info, int64_t base, int line, int col) {
    const LangStmt *def = info->def;
    const LangStructField *fields = def->u.struct_decl.fields;
    size_t n = def->u.struct_decl.n_fields;

    for (size_t i = 0; i < n; i++) {
        SBuf key;
        LVal v;
        bool ok;

        sbuf_init(&key);
        sbuf_puts(&key, prefix);
        sbuf_putc(&key, '.');
        sbuf_puts(&key, fields[i].name);
        memset(&v, 0, sizeof v);
        v.kind = LVAL_INT;
        v.i = base + info->offsets[i];
        ok = define_value(ex, scope, lang_pool_intern(ex->pool, key.data, key.len), true, v, line,
                          col);
        sbuf_free(&key);
        if (!ok) {
            return false;
        }
        /* Nested struct: bind an additional full path ("Name.field.Inner.g"). Same rule as
         * field_type: built-in width names win and never descend into a same-named struct. */
        int64_t w;
        LangStructInfo *sub =
            builtin_width(fields[i].type, &w) ? NULL : struct_find(ex, fields[i].type);
        if (sub) {
            SBuf sub_prefix;
            bool ok2;

            sbuf_init(&sub_prefix);
            sbuf_puts(&sub_prefix, prefix);
            sbuf_putc(&sub_prefix, '.');
            sbuf_puts(&sub_prefix, fields[i].name);
            sbuf_putc(&sub_prefix, '.');
            sbuf_puts(&sub_prefix, fields[i].type);
            ok2 = struct_bind_fields(ex, scope, sub_prefix.data, sub, base + info->offsets[i], line,
                                     col);
            sbuf_free(&sub_prefix);
            if (!ok2) {
                return false;
            }
        }
    }
    return true;
}

bool exec_struct_stmt(Exec *ex, const LangStmt *s, Scope *scope) {
    const char *name = s->u.struct_decl.name;
    const LangStructField *fields = s->u.struct_decl.fields;
    size_t n = s->u.struct_decl.n_fields;
    int64_t align_value = 0;
    int64_t *offsets = NULL;
    int64_t salign = 0, size = 0;
    LangStructInfo *info = NULL;

    if (struct_find(ex, name)) {
        return exec_fail(ex, s->line, s->col, "EX016", "redefinition of '%s'", name);
    }
    for (size_t i = 0; i < n; i++) {
        for (size_t j = i + 1; j < n; j++) {
            if (strcmp(fields[i].name, fields[j].name) == 0) {
                return exec_fail(ex, s->line, s->col, "EX078",
                                 "duplicate field '%s' in struct '%s'", fields[i].name, name);
            }
        }
    }
    if (s->u.struct_decl.has_align) {
        int64_t v = 0;
        if (!eval_expr_int(ex, s->u.struct_decl.align_expr, scope, &v)) {
            return false;
        }
        if (v <= 0 || (v & (v - 1)) != 0) {
            return exec_fail(ex, s->line, s->col, "EX080",
                             "alignment %lld is not a positive power of two", (long long)v);
        }
        align_value = v;
    }

    /* Register first with complete=false so self-reference enters the cycle branch. */
    info = (LangStructInfo *)calloc(1, sizeof *info);
    if (!info) {
        diag_oom();
    }
    info->name = name;
    info->def = s;
    info->next = ex->structs;
    ex->structs = info;

    if (n > 0) {
        offsets = (int64_t *)calloc(n, sizeof *offsets);
        if (!offsets) {
            diag_oom();
        }
    }
    if (!struct_layout(ex, s, align_value, offsets, &salign, &size, s->line, s->col)) {
        free(offsets);
        return false;
    }
    info->size = size;
    info->align = salign;
    info->offsets = offsets;
    info->complete = true;

    /* Flatten into constants: Name.__size__ / Name.__align__ and field offsets. */
    {
        SBuf key;
        LVal v;
        bool ok;

        sbuf_init(&key);
        sbuf_puts(&key, name);
        sbuf_putc(&key, '.');
        sbuf_puts(&key, "__size__");
        memset(&v, 0, sizeof v);
        v.kind = LVAL_INT;
        v.i = size;
        ok = define_value(ex, scope, lang_pool_intern(ex->pool, key.data, key.len), true, v,
                          s->line, s->col);
        sbuf_free(&key);
        if (!ok) {
            return false;
        }
    }
    {
        SBuf key;
        LVal v;
        bool ok;

        sbuf_init(&key);
        sbuf_puts(&key, name);
        sbuf_putc(&key, '.');
        sbuf_puts(&key, "__align__");
        memset(&v, 0, sizeof v);
        v.kind = LVAL_INT;
        v.i = salign;
        ok = define_value(ex, scope, lang_pool_intern(ex->pool, key.data, key.len), true, v,
                          s->line, s->col);
        sbuf_free(&key);
        if (!ok) {
            return false;
        }
    }
    return struct_bind_fields(ex, scope, name, info, 0, s->line, s->col);
}
