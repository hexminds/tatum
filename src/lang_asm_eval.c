/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "lang_asm_internal.h"

#include "outfile.h"

/* lang_asm_eval.c: 表达式求值、符号引用收集、xref、重定位与宽度判据。 */

const char *ref_access_text(RefAccess acc) {
    switch (acc) {
    case REF_ACC_READ:
        return "R";
    case REF_ACC_WRITE:
        return "W";
    case REF_ACC_RW:
        return "RW";
    case REF_ACC_ADDR:
        return "A";
    default:
        return "?";
    }
}

/* ADR-0283 D5: `..tpoff` is a tatum extension (NASM 3.02 has no local-exec
 * special). Its kind stays local to this translation unit. */
enum { WRT_KIND_TPOFF = 5 };

static int wrt_kind(const char *special) {
    if (strcmp(special, "..gotpc") == 0) {
        return WRT_KIND_GOTPC;
    }
    if (strcmp(special, "..gotoff") == 0) {
        return WRT_KIND_GOTOFF;
    }
    if (strcmp(special, "..got") == 0) {
        return WRT_KIND_GOT;
    }
    if (strcmp(special, "..plt") == 0) {
        return WRT_KIND_PLT;
    }
    if (strcmp(special, "..sym") == 0) {
        return WRT_KIND_SYM;
    }
    if (strcmp(special, "..tpoff") == 0) {
        return WRT_KIND_TPOFF;
    }
    return WRT_KIND_NONE;
}

static bool nasm_wrt_check(Asm *a, const char *special, int line, int col) {
    int wk = wrt_kind(special);
    if (wk == WRT_KIND_NONE) {
        diag_error_c_at("AS256", a->file, line, col, "unsupported 'wrt' special symbol '%s'",
                        special);
        return false;
    }
    if (wk == WRT_KIND_TPOFF) {
        if (a->format != LANG_FMT_ELF64) {
            diag_error_c_at("AS020", a->file, line, col,
                            "'wrt ..tpoff' is only available in elf64 output");
            return false;
        }
        return true;
    }
    if (a->format != LANG_FMT_ELF32 && a->format != LANG_FMT_ELF64) {
        diag_error_c_at("AS256", a->file, line, col, "'wrt %s' requires elf32 or elf64 output",
                        special);
        return false;
    }
    return true;
}

/* `wrt` 的字段/加数口径（ADR-0090 D3、ADR-0092 D2–D6，判据来自 NASM 3.02
 * 实测）。`width` 是目标字段宽度（字节），`pc` 是 PC 相对上下文，
 * `signed_disp` 标记 ELF64 的 32 位有符号位移（`[abs]`/`lea`）。
 * 成功时写 `*type`/`*field`/`*addend`；不合法的组合报 AS256 并返回 false。 */
bool wrt_field(Asm *a, const char *special, bool pc, int width, bool signed_disp, int64_t value,
               uint32_t off, uint32_t *type, int64_t *field, int64_t *addend, int line, int col) {
    bool elf32 = a->format == LANG_FMT_ELF32;
    *field = value;
    *addend = value;
    switch (wrt_kind(special)) {
    case WRT_KIND_GOTPC:
        if (width != 4) {
            diag_error_c_at("AS256", a->file, line, col, "'wrt ..gotpc' requires a 32-bit field");
            return false;
        }
        if (pc) {
            *type = LANG_R_X86_64_GOTPCREL;
            *addend = value - 4;
            return true;
        }
        *type = LANG_R_X86_64_GOTPC32;
        *addend = value + (int64_t)off;
        if (elf32) {
            *field = value + (int64_t)off; /* REL：加数就在字段里 */
        } else {
            *field = 0; /* RELA：字段清零 */
        }
        return true;
    case WRT_KIND_GOTOFF:
        if (pc) {
            diag_error_c_at("AS256", a->file, line, col,
                            "ELF format cannot produce PC-relative "
                            "'wrt ..gotoff' references");
            return false;
        }
        if (elf32) {
            if (width != 4) {
                diag_error_c_at("AS256", a->file, line, col,
                                "'wrt ..gotoff' requires a 32-bit field "
                                "in elf32");
                return false;
            }
            *type = LANG_R_ELF32_GOTOFF;
            *addend = value;
            return true;
        }
        if (width != 8) {
            diag_error_c_at("AS256", a->file, line, col,
                            "'wrt ..gotoff' requires a 64-bit field in elf64");
            return false;
        }
        *type = LANG_R_X86_64_GOTOFF64;
        *field = 0;
        *addend = value;
        return true;
    case WRT_KIND_GOT:
        if (pc) {
            if (elf32) {
                diag_error_c_at("AS256", a->file, line, col,
                                "ELF32 format cannot produce PC-relative "
                                "'wrt ..got' references");
                return false;
            }
            if (width != 4) {
                diag_error_c_at("AS256", a->file, line, col,
                                "'wrt ..got' requires a 32-bit field here");
                return false;
            }
            *type = LANG_R_X86_64_GOTPCREL;
            *addend = value - 4;
            return true;
        }
        if (width == 4) {
            *type = LANG_R_X86_64_GOT32;
        } else if (width == 8 && !elf32) {
            *type = LANG_R_X86_64_GOT64;
        } else {
            diag_error_c_at("AS256", a->file, line, col, "'wrt ..got' requires a 32-bit field%s",
                            elf32 ? "" : " or a 64-bit field");
            return false;
        }
        if (!elf32) {
            *field = 0; /* RELA */
        }
        return true;
    case WRT_KIND_PLT:
        if (!pc) {
            diag_error_c_at("AS256", a->file, line, col,
                            "ELF format cannot produce non-PC-relative "
                            "'wrt ..plt' references");
            return false;
        }
        if (width != 4) {
            diag_error_c_at("AS256", a->file, line, col, "'wrt ..plt' requires a 32-bit field");
            return false;
        }
        *type = elf32 ? LANG_R_ELF32_PLT32 : LANG_R_X86_64_PLT32;
        *addend = value - 4;
        if (elf32) {
            *field = value - 4; /* REL */
        } else {
            *field = 0; /* RELA */
        }
        return true;
    case WRT_KIND_SYM:
        if (pc) {
            diag_error_c_at("AS256", a->file, line, col,
                            "'wrt ..sym' requires a non-PC-relative field");
            return false;
        }
        if (width == 8 && elf32) {
            diag_error_c_at("AS256", a->file, line, col,
                            "'wrt ..sym' requires a 32-bit or narrower field "
                            "in elf32");
            return false;
        }
        if (width != 1 && width != 2 && width != 4 && width != 8) {
            diag_error_c_at("AS256", a->file, line, col,
                            "'wrt ..sym' requires a 1/2/4/8-byte field");
            return false;
        }
        *type =
            (width == 4 && signed_disp && !elf32) ? LANG_R_X86_64_32S : reloc_type_for_width(width);
        if (!elf32) {
            *field = 0; /* RELA */
        }
        return true;
    case WRT_KIND_TPOFF:
        /* ADR-0283 D5: ELF64 local-exec TLS offset, 32-bit non-PC field. */
        if (a->format != LANG_FMT_ELF64) {
            diag_error_c_at("AS020", a->file, line, col,
                            "'wrt ..tpoff' is only available in elf64 output");
            return false;
        }
        if (pc) {
            diag_error_c_at("AS256", a->file, line, col,
                            "'wrt ..tpoff' requires a non-PC-relative field");
            return false;
        }
        if (width != 4) {
            diag_error_c_at("AS256", a->file, line, col, "'wrt ..tpoff' requires a 32-bit field");
            return false;
        }
        *type = LANG_R_X86_64_TPOFF32;
        *field = 0; /* RELA */
        *addend = value;
        return true;
    default:
        diag_error_c_at("AS256", a->file, line, col, "unsupported 'wrt' special symbol '%s'",
                        special);
        return false;
    }
}

/* ================================================================
 * 汇编期表达式求值（原子只允许数字与符号引用）
 * ================================================================ */

/* 记录一次符号引用（ADR-0028；访问类见 ADR-0065）。只在清单开启时收集；
 * 同一 (名字, 行, 列) 只记一次——分支松弛与两趟求值会重复命中同一处引用。
 * 访问类不进键：一个记号只有一种角色，同位置出现两种类就是缺陷
 * （ADR-0065 D5）。
 *
 * 去重走开放寻址表（ADR-0034 D1）：原先线性扫已收集表，规模一上来就是
 * 二次（10 万条引用 10.7s）。表项存名字指针，名字的副本归 xrefs[]。 */
#define XREF_MIN_SLOTS 256u

static uint64_t xref_hash(const char *name, int line, int col) {
    uint64_t h = 1469598103934665603ULL; /* FNV-1a */
    for (const char *s = name; *s; s++) {
        h ^= (unsigned char)*s;
        h *= 1099511628211ULL;
    }
    h ^= (uint64_t)(uint32_t)line;
    h *= 1099511628211ULL;
    h ^= (uint64_t)(uint32_t)col;
    h *= 1099511628211ULL;
    return h;
}

/* 重建为 ns 个槽（2 的幂）并把现有表项重挂进去。 */
static void xref_slots_grow(Asm *a, size_t ns) {
    XrefSlot *slots = (XrefSlot *)calloc(ns, sizeof *slots);
    if (!slots) {
        diag_oom();
    }
    for (size_t k = 0; k < a->xref_nbuckets; k++) {
        XrefSlot *old = &a->xref_slots[k];
        if (!old->name) {
            continue;
        }
        size_t j = (size_t)(old->hash & (uint64_t)(ns - 1));
        while (slots[j].name) {
            j = (j + 1) & (ns - 1);
        }
        slots[j] = *old;
    }
    free(a->xref_slots);
    a->xref_slots = slots;
    a->xref_nbuckets = ns;
}

static void asm_note_ref(Asm *a, const char *name, int line, int col, RefAccess acc) {
    if (!a->want_list) {
        return;
    }
    if (acc == REF_ACC_NONE) { /* 未分类即缺陷：宁可显式标 A 也不留空 */
        acc = REF_ACC_ADDR;
    }
    if (!a->xref_slots) {
        xref_slots_grow(a, XREF_MIN_SLOTS);
    }
    uint64_t h = xref_hash(name, line, col);
    size_t mask = a->xref_nbuckets - 1;
    size_t j = (size_t)(h & (uint64_t)mask);
    while (a->xref_slots[j].name) {
        if (a->xref_slots[j].hash == h && a->xref_slots[j].line == line &&
            a->xref_slots[j].col == col && strcmp(a->xref_slots[j].name, name) == 0) {
            return;
        }
        j = (j + 1) & mask;
    }
    if (a->n_xrefs == a->cap_xrefs) {
        size_t ncap = a->cap_xrefs ? a->cap_xrefs * 2 : 16;
        a->xrefs = (XrefRec *)xrealloc(a->xrefs, ncap * sizeof *a->xrefs);
        a->cap_xrefs = ncap;
    }
    XrefRec *rec = &a->xrefs[a->n_xrefs++];
    rec->name = (char *)xmalloc(strlen(name) + 1);
    strcpy(rec->name, name);
    rec->line = line;
    rec->col = col;
    rec->acc = acc;

    a->xref_slots[j].name = rec->name;
    a->xref_slots[j].hash = h;
    a->xref_slots[j].line = line;
    a->xref_slots[j].col = col;
    if (a->n_xrefs * 10 > a->xref_nbuckets * 7) { /* 装载因子 0.7 */
        xref_slots_grow(a, a->xref_nbuckets * 2);
    }
}

bool asm_parse_int(const Asm *a, const char *s, int64_t *out) {
    if (a->masm && a->masm_radix != 10 && s && s[0] != '\0') {
        size_t len = strlen(s);
        bool has_prefix = (len > 2 && s[0] == '0' &&
                           (s[1] == 'x' || s[1] == 'X' || s[1] == 'b' || s[1] == 'B' ||
                            s[1] == 'o' || s[1] == 'O'));
        char last = s[len - 1];
        bool has_suffix = (last == 'h' || last == 'H' || last == 'b' || last == 'B' ||
                           last == 'o' || last == 'O' || last == 'q' || last == 'Q' ||
                           last == 'd' || last == 'D' || last == 't' || last == 'T');
        if (!has_prefix && !has_suffix && s[0] >= '0' && s[0] <= '9') {
            char *endp = NULL;
            uint64_t uv = strtoull(s, &endp, a->masm_radix);
            if (endp && *endp == '\0') {
                *out = (int64_t)uv;
                return true;
            }
        }
    }
    if (a->asm86) {
        return lang_parse_int_asm86(s, out);
    }
    return a->nasm ? lang_parse_int_nasm(s, out) : lang_parse_int(s, out);
}

/* ================================================================
 * Assembly-time and layout-time introspection (ADR-0250 D2-D4)
 * ================================================================ */

/* Section name visible to __SECTION__ / section_of() at an assertion site.
 * An assertion before any section directive belongs to the default ".text". */
static const char *intro_section_name(const Asm *a, int sec) {
    if (sec >= 0 && (size_t)sec < a->n_secs && a->secs[sec].name) {
        return a->secs[sec].name;
    }
    return ".text";
}

/* Section a Tier B/C section-attribute name observes. Outside #assert this is
 * the current section (sec_current creates the default ".text" like `$`/`$$`);
 * inside #assert it is the pass-1 recorded section, or NULL for an assertion
 * before any section directive (the default ".text" is then observed without
 * materializing it, so a #assert never changes section order). */
static const Section *intro_section(Asm *a) {
    if (a->in_assert) {
        if (a->assert_sec >= 0 && (size_t)a->assert_sec < a->n_secs) {
            return &a->secs[a->assert_sec];
        }
        return NULL;
    }
    return &a->secs[sec_current(a)];
}

/* Default flags/attr_align for a fresh ".text", mirroring sec_ensure's
 * per-format initialization (ADR-0255 D2/D3). Used when an #assert before any
 * section directive queries section attributes. */
static void intro_text_defaults(const Asm *a, uint32_t *flags, uint64_t *align) {
    if (lang_fmt_is_obj(a->format)) {
        LangSecType stype;
        sec_default_attrs(".text", &stype, flags, align);
    } else if (a->nasm) {
        *flags = ELF64_SHF_ALLOC | ELF64_SHF_EXECINSTR;
        *align = 4;
    } else {
        *flags = ELF64_SHF_ALLOC;
        *align = 1;
    }
}

/* Tier B/C names in a numeric context. Returns 1 = handled, 0 = not an
 * introspection builtin, -1 = rejected (diagnostic already reported). */
static int intro_eval_ident(Asm *a, const LangExpr *e, int64_t *out) {
    if (strcmp(e->u.text, "__BITS__") == 0) {
        *out = a->bits;
        return 1;
    }
    if (strcmp(e->u.text, "__SECTION__") == 0) {
        diag_error_c_at("EX070", a->file, e->line, e->col,
                        "'__SECTION__' is string-valued and can only be compared inside '#assert'");
        return -1;
    }
    if (strcmp(e->u.text, "__CPU__") == 0) {
        diag_error_c_at("EX070", a->file, e->line, e->col,
                        "'__CPU__' is string-valued and can only be compared inside '#assert'");
        return -1;
    }
    if (strcmp(e->u.text, "__FORMAT__") == 0) {
        diag_error_c_at("EX070", a->file, e->line, e->col,
                        "'__FORMAT__' is string-valued and can only be compared inside '#assert'");
        return -1;
    }
    if (strcmp(e->u.text, "__SECTION_FLAGS__") == 0) {
        const Section *s = intro_section(a);
        if (s) {
            *out = (int64_t)s->flags;
        } else {
            uint32_t flags;
            uint64_t align;
            intro_text_defaults(a, &flags, &align);
            *out = (int64_t)flags;
        }
        return 1;
    }
    if (strcmp(e->u.text, "__SECTION_ALIGN__") == 0) {
        if (!a->in_assert) {
            diag_error_c_at("EX070", a->file, e->line, e->col,
                            "'__SECTION_ALIGN__' is only allowed inside '#assert'");
            return -1;
        }
        const Section *s = intro_section(a);
        uint64_t attr_align;
        uint64_t max_align;
        if (s) {
            attr_align = s->attr_align;
            max_align = s->max_align;
        } else {
            uint32_t flags;
            intro_text_defaults(a, &flags, &attr_align);
            max_align = 1;
        }
        /* Mirror asm_finalize_obj's os->align: attr_align for NASM -f bin,
         * otherwise max(attr_align, max_align) (ADR-0255 D3). */
        bool bin_section_align = a->nasm && a->format == LANG_FMT_BIN;
        *out = bin_section_align ? (int64_t)attr_align
                                 : (int64_t)(attr_align > max_align ? attr_align : max_align);
        return 1;
    }
    if (strcmp(e->u.text, "__SECTION_TYPE__") == 0) {
        const Section *s = intro_section(a);
        *out = s ? (int64_t)s->type : (int64_t)LANG_SEC_PROGBITS;
        return 1;
    }
    if (strcmp(e->u.text, "__SECTION_BITS__") == 0) {
        const Section *s = intro_section(a);
        *out = s ? (int64_t)s->bits : (int64_t)a->bits;
        return 1;
    }
    if (strcmp(e->u.text, "__ORG__") == 0) {
        *out = (int64_t)a->org_base;
        return 1;
    }
    if (strcmp(e->u.text, "__SECTION_SIZE__") == 0) {
        if (!a->in_assert) {
            diag_error_c_at("EX070", a->file, e->line, e->col,
                            "'__SECTION_SIZE__' is only allowed inside '#assert'");
            return -1;
        }
        const Section *s = intro_section(a);
        *out = s ? (int64_t)s->size : 0;
        return 1;
    }
    return 0;
}

/* Final symbol record for a name in Asm.sym_order, or NULL. Equ constants and
 * undefined names have no LangObjSym record, so they resolve to NULL (ADR-0255
 * D3: those report 0 for the whole metadata family). */
static const LangObjSym *intro_sym_rec(const Asm *a, const char *name) {
    for (size_t i = 0; i < a->n_sym_order; i++) {
        if (asm_name_eq(a, a->sym_order[i].name, name)) {
            return &a->sym_order[i];
        }
    }
    return NULL;
}

static int intro_eval_call(Asm *a, const LangExpr *e, int64_t *out) {
    const char *fn = e->u.call.name;
    if (e->u.call.ns != NULL || e->u.call.chained) {
        return 0;
    }
    if (strcmp(fn, "cpu_has") == 0) {
        if (e->u.call.n_args != 1 || e->u.call.args[0]->kind != LANG_EXPR_STRING) {
            diag_error_c_at("EX024", a->file, e->line, e->col,
                            "cpu_has() expects one string literal");
            return -1;
        }
        const char *lit = e->u.call.args[0]->u.text;
        size_t n = strlen(lit);
        if (n < 3 || lit[0] != '"' || lit[n - 1] != '"') {
            diag_error_c_at("EX024", a->file, e->line, e->col,
                            "cpu_has() expects one string literal");
            return -1;
        }
        char key[64];
        if (n - 2 >= sizeof key) {
            diag_error_c_at("EX028", a->file, e->line, e->col, "unknown ISA feature");
            return -1;
        }
        memcpy(key, lit + 1, n - 2);
        key[n - 2] = '\0';
        const CpuDef *d = cpu_isa_lookup(key);
        if (!d) {
            diag_error_c_at("EX028", a->file, e->line, e->col, "unknown ISA feature '%s'", key);
            return -1;
        }
        *out = cpu_has(a, d->feat) ? 1 : 0;
        return 1;
    }
    if (strcmp(fn, "sym_kind") == 0) {
        if (!a->in_assert) {
            diag_error_c_at("EX070", a->file, e->line, e->col,
                            "'sym_kind' is only allowed inside '#assert'");
            return -1;
        }
        if (e->u.call.n_args != 1 || e->u.call.args[0]->kind != LANG_EXPR_IDENT) {
            diag_error_c_at("EX024", a->file, e->line, e->col, "sym_kind() expects one identifier");
            return -1;
        }
        const char *name = e->u.call.args[0]->u.text;
        int64_t dummy = 0;
        if (asm_equ_find(a, name, &dummy)) {
            *out = 2; /* Equ */
        } else if (decl_find(a->extern_decls, a->n_externs, name)) {
            *out = 3; /* Extern */
        } else if (asm_sym_find(a, name)) {
            *out = 1; /* Label */
        } else {
            *out = 0; /* Undefined */
        }
        return 1;
    }
    if (strcmp(fn, "sym_type") == 0 || strcmp(fn, "sym_bind") == 0 || strcmp(fn, "sym_vis") == 0 ||
        strcmp(fn, "sym_global") == 0) {
        if (!a->in_assert) {
            diag_error_c_at("EX070", a->file, e->line, e->col,
                            "'%s' is only allowed inside '#assert'", fn);
            return -1;
        }
        if (e->u.call.n_args != 1 || e->u.call.args[0]->kind != LANG_EXPR_IDENT) {
            diag_error_c_at("EX024", a->file, e->line, e->col, "%s() expects one identifier", fn);
            return -1;
        }
        const char *name = e->u.call.args[0]->u.text;
        const LangObjSym *rec = intro_sym_rec(a, name);
        if (strcmp(fn, "sym_type") == 0) {
            *out = rec ? (int64_t)rec->sym_type : 0;
        } else if (strcmp(fn, "sym_bind") == 0) {
            /* Derived binding, matching asm_finalize_obj / lang_obj_add_sym:
             * explicit non-LOCAL bind wins, else GLOBAL iff exported. */
            *out = rec ? (rec->bind != LANG_BIND_LOCAL ? (int64_t)rec->bind
                                                       : (rec->global ? (int64_t)LANG_BIND_GLOBAL
                                                                      : (int64_t)LANG_BIND_LOCAL))
                       : 0;
        } else if (strcmp(fn, "sym_vis") == 0) {
            *out = rec ? (int64_t)rec->vis : 0;
        } else {
            *out = rec ? (rec->global ? 1 : 0) : 0;
        }
        return 1;
    }
    if (strcmp(fn, "sym_offset") == 0 || strcmp(fn, "sym_common_size") == 0 ||
        strcmp(fn, "sym_common_align") == 0 || strcmp(fn, "sym_private_extern") == 0) {
        if (!a->in_assert) {
            diag_error_c_at("EX070", a->file, e->line, e->col,
                            "'%s' is only allowed inside '#assert'", fn);
            return -1;
        }
        if (e->u.call.n_args != 1 || e->u.call.args[0]->kind != LANG_EXPR_IDENT) {
            diag_error_c_at("EX024", a->file, e->line, e->col, "%s() expects one identifier", fn);
            return -1;
        }
        const char *name = e->u.call.args[0]->u.text;
        const LangObjSym *rec = intro_sym_rec(a, name);
        if (strcmp(fn, "sym_offset") == 0) {
            *out = rec ? (int64_t)rec->offset : 0;
        } else if (strcmp(fn, "sym_common_size") == 0) {
            *out = rec ? (int64_t)rec->common_size : 0;
        } else if (strcmp(fn, "sym_common_align") == 0) {
            *out = rec ? (int64_t)rec->common_align : 0;
        } else {
            *out = rec ? (rec->private_extern ? 1 : 0) : 0;
        }
        return 1;
    }
    if (strcmp(fn, "section_of") == 0) {
        diag_error_c_at("EX070", a->file, e->line, e->col,
                        "'section_of' is string-valued and can only be compared inside '#assert'");
        return -1;
    }
    return 0;
}

bool asm_eval(Asm *a, const LangExpr *e, int64_t *out, RefAccess acc) {
    switch (e->kind) {
    case LANG_EXPR_NUMBER:
        if (!asm_parse_int(a, e->u.text, out)) {
            diag_error_c_at("AS010", a->file, e->line, e->col, "invalid integer literal '%s'",
                            e->u.text);
            return false;
        }
        return true;

    case LANG_EXPR_FLOAT:
        diag_error_c_at("AS011", a->file, e->line, e->col,
                        "floating-point literal is only allowed in float/double "
                        "initializers");
        return false;

    case LANG_EXPR_STRING: {
        /* asm_eval 只持有字面量原文，借用临时记号交给解码器。 */
        LangTok t;
        t.kind = LANG_TOK_STRING;
        t.text = e->u.text;
        t.line = e->line;
        t.col = e->col;
        return decode_char_const(a, &t, out);
    }

    case LANG_EXPR_CURRENT: {
        /* Inside #assert, `$` is the position recorded in pass 1 (ADR-0250 D3). */
        if (a->in_assert) {
            int sec = a->assert_sec;
            uint64_t base = a->org_base + (sec >= 0 ? a->secs[sec].file_off : 0);
            *out = (int64_t)(base + a->assert_off);
            return true;
        }
        /* 绝对空间里 `$` 是绝对位置（ADR-0209 D2）。 */
        if (a->abs_depth > 0) {
            *out = a->abs_base + a->abs_off;
            return true;
        }
        /* 松弛阶段：`$` 必须按被求值语句自身的位置计算，而非
         * 求值时刻 a->cur 指向的节末尾（见 relax_step）。 */
        if (a->has_cur_override) {
            *out = a->cur_override;
            return true;
        }
        int sec = sec_current(a);
        uint64_t off = (a->pass == 1) ? a->secs[sec].size : a->secs[sec].bytes.len;
        *out = (int64_t)(a->org_base + a->secs[sec].file_off + off);
        return true;
    }

    case LANG_EXPR_SECBASE: {
        if (a->in_assert) {
            int sec = a->assert_sec;
            *out = (int64_t)(a->org_base + (sec >= 0 ? a->secs[sec].file_off : 0));
            return true;
        }
        /* 绝对空间里 `$$` 是空间基址（ADR-0209 D2）。 */
        if (a->abs_depth > 0) {
            *out = a->abs_base;
            return true;
        }
        /* `$$`（ADR-0073 D2）：与 `$` 共用同一条「org 基址 + 节拼接偏移」
         * 折算，只是不含节内偏移。松弛期的 cur_override 只改「当前位置」，
         * 节基址不随之变化，故这里不看它。 */
        int sec = sec_current(a);
        *out = (int64_t)(a->org_base + a->secs[sec].file_off);
        return true;
    }

    case LANG_EXPR_IDENT: {
        int intro = intro_eval_ident(a, e, out);
        if (intro != 0) {
            return intro > 0;
        }
        int64_t cv;
        if (asm_equ_find(a, e->u.text, &cv)) {
            *out = cv; /* `equ` 常量是纯数值，不记符号引用也不产生重定位 */
            return true;
        }
        const LangSymbol *sym = asm_sym_find(a, e->u.text);
        asm_note_ref(a, e->u.text, e->line, e->col, acc);
        if (!sym) {
            diag_error_c_at("AS012", a->file, e->line, e->col, "undefined symbol '%s'", e->u.text);
            return false;
        }
        if (sym->section < 0) {
            /* 组符号（LANG_SEC_GROUP）没有节内地址；第一趟按 0 占位，
             * 第二趟的段值上下文由 eval_write 产出段基址修正。 */
            *out = 0;
            return true;
        }
        *out = (int64_t)(sym->base + a->secs[sym->section].file_off + sym->offset);
        return true;
    }

    case LANG_EXPR_CALL: {
        int intro = intro_eval_call(a, e, out);
        if (intro != 0) {
            return intro > 0;
        }
        diag_error_c_at("AS013", a->file, e->line, e->col,
                        "function calls are not supported in assembly operands");
        return false;
    }

    case LANG_EXPR_WRT:
        if (!nasm_wrt_check(a, e->u.wrt.special, e->line, e->col)) {
            return false;
        }
        return asm_eval(a, e->u.wrt.expr, out, acc);

    case LANG_EXPR_MEMBER: {
        /* MASM `base.field`（ADR-0231 B4）：base 是类型名时按「类型.字段」
         * 返回字段偏移；base 是数据变量时按变量关联的类型查字段偏移，
         * 值为变量地址 + 偏移。 */
        const LangExpr *base = e->u.member.base;
        const char *field = e->u.member.field;
        const char *type = NULL;
        bool is_type = false;

        if (base->kind == LANG_EXPR_IDENT) {
            if (masm_type_find(a, base->u.text)) {
                type = base->u.text;
                is_type = true;
            } else {
                type = masm_sym_ty_find(a, base->u.text);
            }
        }
        if (!type) {
            diag_error_c_at("AS282", a->file, e->line, e->col,
                            "member access requires a typed base");
            return false;
        }
        /* typedef 别名递归解析到最终目标类型。 */
        const MasmType *t = masm_type_find(a, type);
        for (int depth = 0; t && t->kind == MASM_TY_TYPEDEF && t->target && depth < 32; depth++) {
            t = masm_type_find(a, t->target);
        }
        if (!t) {
            diag_error_c_at("AS012", a->file, e->line, e->col, "undefined type '%s'", type);
            return false;
        }
        const MasmField *f = masm_field_find(a, t, field);
        if (!f) {
            diag_error_c_at("AS282", a->file, e->line, e->col, "type '%s' has no field '%s'", type,
                            field);
            return false;
        }
        if (is_type) {
            *out = f->offset;
            return true;
        }
        int64_t base_val = 0;
        if (!asm_eval(a, base, &base_val, acc)) {
            return false;
        }
        *out = base_val + f->offset;
        return true;
    }

    case LANG_EXPR_UNARY: {
        int64_t v;
        if (strcmp(e->u.unary.op, "offset") == 0) {
            /* ASM86 的 `OFFSET sym`（ADR-0162 D2）：符号值已经是段内偏移，
             * 这里只求值、不再折算物理地址。 */
            return asm_eval(a, e->u.unary.operand, out, acc);
        }
        /* MASM `MASK f` / `WIDTH f`（ADR-0231 B4）：查询 RECORD 字段的
         * 位掩码与位宽。字段名可为裸名（全局唯一）或 `record.field`。 */
        if (a->masm &&
            (strcmp(e->u.unary.op, "mask") == 0 || strcmp(e->u.unary.op, "width") == 0)) {
            const LangExpr *arg = e->u.unary.operand;
            const char *fname = NULL;
            const char *tname = NULL;
            if (arg->kind == LANG_EXPR_IDENT) {
                fname = arg->u.text;
            } else if (arg->kind == LANG_EXPR_MEMBER &&
                       arg->u.member.base->kind == LANG_EXPR_IDENT) {
                tname = arg->u.member.base->u.text;
                fname = arg->u.member.field;
            } else {
                diag_error_c_at("AS282", a->file, e->line, e->col,
                                "MASM operator '%s' requires a record field", e->u.unary.op);
                return false;
            }
            const MasmField *f = NULL;
            if (tname) {
                const MasmType *t = masm_type_find(a, tname);
                if (t && t->kind == MASM_TY_RECORD) {
                    f = masm_field_find(a, t, fname);
                }
            } else {
                for (size_t i = 0; i < a->n_masm_types; i++) {
                    const MasmType *t = &a->masm_types[i];
                    if (t->kind != MASM_TY_RECORD) {
                        continue;
                    }
                    f = masm_field_find(a, t, fname);
                    if (f) {
                        break;
                    }
                }
            }
            if (!f) {
                diag_error_c_at("AS012", a->file, arg->line, arg->col,
                                "undefined record field '%s'", fname);
                return false;
            }
            *out = strcmp(e->u.unary.op, "mask") == 0 ? f->mask : f->width;
            return true;
        }
        if ((a->masm &&
             (strcmp(e->u.unary.op, "seg") == 0 || strcmp(e->u.unary.op, "type") == 0 ||
              strcmp(e->u.unary.op, "length") == 0 || strcmp(e->u.unary.op, "size") == 0)) ||
            (a->nasm && strcmp(e->u.unary.op, "seg") == 0)) {
            const LangExpr *arg = e->u.unary.operand;
            if (arg->kind != LANG_EXPR_IDENT) {
                diag_error_c_at("AS282", a->file, e->line, e->col,
                                "MASM operator '%s' requires a symbol", e->u.unary.op);
                return false;
            }
            const char *name = arg->u.text;
            const LangSymbol *sym = asm_sym_find(a, name);
            if (strcmp(e->u.unary.op, "seg") == 0) {
                int sec = sec_find(a, name);
                if (sec < 0 && sym) {
                    sec = sym->section;
                }
                if (sec < 0) {
                    diag_error_c_at("AS012", a->file, arg->line, arg->col, "undefined symbol '%s'",
                                    name);
                    return false;
                }
                if (!a->secs[sec].absolute) {
                    diag_error_c_at("AS282", a->file, e->line, e->col,
                                    a->nasm ? "NASM 'SEG' requires an absolute "
                                              "segment or 16-bit OMF output"
                                            : "MASM 'SEG' requires an absolute "
                                              "segment");
                    return false;
                }
                *out = (int64_t)(a->secs[sec].abs_base >> 4);
                return true;
            }
            int width = asm86_width_find(a, name);
            bool known = width != 0 || sym != NULL;
            if (!known) {
                diag_error_c_at("AS012", a->file, arg->line, arg->col, "undefined symbol '%s'",
                                name);
                return false;
            }
            if (strcmp(e->u.unary.op, "type") == 0) {
                *out = width ? width : (asm86_far_find(a, name) ? 0xFFFD : 0xFFFE);
                return true;
            }
            int64_t length = asm86_length_find(a, name);
            if (strcmp(e->u.unary.op, "length") == 0) {
                *out = length;
                return true;
            }
            int64_t type = width ? width : (asm86_far_find(a, name) ? 0xFFFD : 0xFFFE);
            *out = type * length;
            return true;
        }
        if (!asm_eval(a, e->u.unary.operand, &v, acc)) {
            return false;
        }
        /* ASM86 16-bit `NOT const` for 8-bit masks (`NOT 80H` -> 7FH, ADR-0162 D2):
         * restricted to 16-bit mode so 32/64-bit MASM `and rax, NOT 7` uses
         * full-width bitwise NOT instead of truncating to 0xF8 (BUG-062 / TC-414). */
        if (a->asm86 && a->bits == 16 && strcmp(e->u.unary.op, "~") == 0 && v >= 0 && v <= 0xFF) {
            *out = (int64_t)((~v) & 0xFF);
            return true;
        }
        return lang_eval_unary(e->u.unary.op, v, out);
    }

    case LANG_EXPR_BINARY: {
        const char *op = e->u.binary.op;
        int64_t l, r;

        if (!asm_eval(a, e->u.binary.lhs, &l, acc)) {
            return false;
        }
        /* 逻辑运算短路求值 */
        if (strcmp(op, "&&") == 0) {
            if (l == 0) {
                *out = 0;
                return true;
            }
            if (!asm_eval(a, e->u.binary.rhs, &r, acc)) {
                return false;
            }
            *out = r != 0 ? 1 : 0;
            return true;
        }
        if (strcmp(op, "||") == 0) {
            if (l != 0) {
                *out = 1;
                return true;
            }
            if (!asm_eval(a, e->u.binary.rhs, &r, acc)) {
                return false;
            }
            *out = r != 0 ? 1 : 0;
            return true;
        }
        if (!asm_eval(a, e->u.binary.rhs, &r, acc)) {
            return false;
        }
        return lang_eval_binary(a->file, e->line, e->col, op, l, r, out);
    }

    case LANG_EXPR_SCOPE:
        /* 命名空间成员只在执行期解析（ADR-0241 D3.3），汇编期求值不支持。 */
        break;
    }
    diag_error_c_at("AS014", a->file, e->line, e->col, "unsupported expression");
    return false;
}

/* 引用感知表达式求值（仅 elf64 使用；eval_write 的底层）。
 * 符号按 0 参与整数运算，由 coef/contrib 记录；合并与重定位决策由
 * eval_write 完成。 */
static bool asm_eval_refs(Asm *a, const LangExpr *e, SymRefs *out, RefAccess acc) {
    memset(out, 0, sizeof *out);
    switch (e->kind) {
    case LANG_EXPR_NUMBER:
        if (!asm_parse_int(a, e->u.text, &out->value)) {
            diag_error_c_at("AS010", a->file, e->line, e->col, "invalid integer literal '%s'",
                            e->u.text);
            return false;
        }
        return true;

    case LANG_EXPR_FLOAT:
        diag_error_c_at("AS011", a->file, e->line, e->col,
                        "floating-point literal is only allowed in float/double "
                        "initializers");
        return false;

    case LANG_EXPR_STRING: {
        LangTok t;
        t.kind = LANG_TOK_STRING;
        t.text = e->u.text;
        t.line = e->line;
        t.col = e->col;
        return decode_char_const(a, &t, &out->value);
    }

    case LANG_EXPR_CURRENT: {
        if (a->in_assert) {
            int sec = a->assert_sec;
            uint64_t base = a->org_base + (sec >= 0 ? a->secs[sec].file_off : 0);
            out->value = (int64_t)(base + a->assert_off);
            return true;
        }
        int sec = sec_current(a);
        uint64_t off = (a->pass == 1) ? a->secs[sec].size : a->secs[sec].bytes.len;
        out->refs[0].is_section = true;
        out->refs[0].coef = 1;
        out->refs[0].contrib = (int64_t)(a->org_base + a->secs[sec].file_off + off);
        out->n_refs = 1;
        return true;
    }

    case LANG_EXPR_SECBASE: {
        if (a->in_assert) {
            int sec = a->assert_sec;
            out->value = (int64_t)(a->org_base + (sec >= 0 ? a->secs[sec].file_off : 0));
            return true;
        }
        int sec = sec_current(a);
        out->refs[0].is_section = true;
        out->refs[0].coef = 1;
        out->refs[0].contrib = (int64_t)(a->org_base + a->secs[sec].file_off);
        out->n_refs = 1;
        return true;
    }

    case LANG_EXPR_IDENT: {
        int intro = intro_eval_ident(a, e, &out->value);
        if (intro != 0) {
            return intro > 0;
        }
        int64_t cv;
        if (asm_equ_find(a, e->u.text, &cv)) {
            out->value = cv; /* 常量：纯数值，不贡献 refs */
            return true;
        }
    }
        /* ADR-0065 D1：obj 格式的符号操作数只走这条路（第二趟 eval_write），
         * 原先这里不记引用，于是清单里只剩分支目标——`-f elf64` 下
         * `mov eax, [msg]` 一类全丢。去重键与 asm_eval 共用，两趟命中同一
         * 位置只留一条。 */
        asm_note_ref(a, e->u.text, e->line, e->col, acc);
        if (!asm_sym_find(a, e->u.text) && !decl_find(a->extern_decls, a->n_externs, e->u.text)) {
            diag_error_c_at("AS012", a->file, e->line, e->col, "undefined symbol '%s'", e->u.text);
            return false;
        }
        out->refs[0].name = e->u.text; /* 借用表达式原文 */
        out->refs[0].coef = 1;
        out->n_refs = 1;
        return true;

    case LANG_EXPR_CALL: {
        int intro = intro_eval_call(a, e, &out->value);
        if (intro != 0) {
            return intro > 0;
        }
        diag_error_c_at("AS013", a->file, e->line, e->col,
                        "function calls are not supported in assembly operands");
        return false;
    }

    case LANG_EXPR_WRT:
        if (!asm_eval_refs(a, e->u.wrt.expr, out, acc)) {
            return false;
        }
        if (out->wrt && strcmp(out->wrt, e->u.wrt.special) != 0) {
            diag_error_c_at("AS256", a->file, e->line, e->col, "conflicting 'wrt' modifiers");
            return false;
        }
        out->wrt = e->u.wrt.special;
        return true;

    case LANG_EXPR_UNARY: {
        if (!asm_eval_refs(a, e->u.unary.operand, out, acc)) {
            return false;
        }
        const char *op = e->u.unary.op;
        if (strcmp(op, "+") == 0 || strcmp(op, "offset") == 0) {
            return true;
        }
        if (strcmp(op, "-") == 0) {
            out->value = (int64_t)(0u - (uint64_t)out->value);
            for (int i = 0; i < out->n_refs; i++) {
                out->refs[i].coef = -out->refs[i].coef;
            }
            return true;
        }
        if (out->n_refs > 0) {
            diag_error_c_at("AS015", a->file, e->line, e->col,
                            "symbol reference cannot be used with operator "
                            "'%s'",
                            op);
            return false;
        }
        return lang_eval_unary(op, out->value, &out->value);
    }

    case LANG_EXPR_BINARY: {
        const char *op = e->u.binary.op;
        SymRefs l, r;

        if (strcmp(op, "&&") == 0 || strcmp(op, "||") == 0) {
            if (!asm_eval_refs(a, e->u.binary.lhs, &l, acc)) {
                return false;
            }
            if (l.n_refs > 0) {
                diag_error_c_at("AS015", a->file, e->line, e->col,
                                "symbol reference cannot be used with operator "
                                "'%s'",
                                op);
                return false;
            }
            bool sc = strcmp(op, "&&") == 0 ? l.value == 0 : l.value != 0;
            if (sc) {
                out->value = strcmp(op, "&&") == 0 ? 0 : 1;
                return true;
            }
            if (!asm_eval_refs(a, e->u.binary.rhs, &r, acc)) {
                return false;
            }
            if (r.n_refs > 0) {
                diag_error_c_at("AS015", a->file, e->line, e->col,
                                "symbol reference cannot be used with operator "
                                "'%s'",
                                op);
                return false;
            }
            out->value = r.value != 0 ? 1 : 0;
            return true;
        }

        if (!asm_eval_refs(a, e->u.binary.lhs, &l, acc)) {
            return false;
        }
        if (!asm_eval_refs(a, e->u.binary.rhs, &r, acc)) {
            return false;
        }
        if (strcmp(op, "+") == 0 || strcmp(op, "-") == 0) {
            int64_t rv = r.value;
            if (strcmp(op, "-") == 0) {
                for (int i = 0; i < r.n_refs; i++) {
                    r.refs[i].coef = -r.refs[i].coef;
                }
                rv = (int64_t)(0u - (uint64_t)rv);
            }
            if (l.n_refs + r.n_refs > 8) {
                diag_error_c_at("AS016", a->file, e->line, e->col,
                                "too many symbol references in expression");
                return false;
            }
            out->value = (int64_t)((uint64_t)l.value + (uint64_t)rv);
            memcpy(out->refs, l.refs, (size_t)l.n_refs * sizeof l.refs[0]);
            memcpy(out->refs + l.n_refs, r.refs, (size_t)r.n_refs * sizeof r.refs[0]);
            out->n_refs = l.n_refs + r.n_refs;
            return true;
        }
        if (l.n_refs > 0 || r.n_refs > 0) {
            diag_error_c_at("AS015", a->file, e->line, e->col,
                            "symbol reference cannot be used with operator "
                            "'%s'",
                            op);
            return false;
        }
        return lang_eval_binary(a->file, e->line, e->col, op, l.value, r.value, &out->value);
    }

    case LANG_EXPR_MEMBER:
    case LANG_EXPR_SCOPE:
        /* 成员访问与命名空间成员不进入可重定位引用求值路径。 */
        break;
    }
    diag_error_c_at("AS014", a->file, e->line, e->col, "unsupported expression");
    return false;
}

/* 合并同名引用（coef 求和），返回独立符号数。合并后 refs[0..*n-1]
 * 为各独立符号的累计 coef。 */
static int refs_merge(SymRefs *r) {
    int n = 0;
    for (int i = 0; i < r->n_refs; i++) {
        SymRef *x = &r->refs[i];
        bool found = false;
        for (int k = 0; k < n; k++) {
            SymRef *y = &r->refs[k];
            bool same =
                x->is_section == y->is_section &&
                ((x->is_section) || strcmp(x->name ? x->name : "", y->name ? y->name : "") == 0);
            if (same) {
                y->coef += x->coef;
                y->contrib += x->contrib;
                found = true;
                break;
            }
        }
        if (!found) {
            r->refs[n++] = *x;
        }
    }
    /* 系数消成 0 的项（`sym - sym`、`(a - a)`）不再算引用：否则
     * `[tbl + (m - m)]` 会被当成「两个符号之和」报 AS018。 */
    int m = 0;
    for (int i = 0; i < n; i++) {
        if (r->refs[i].coef != 0) {
            r->refs[m++] = r->refs[i];
        }
    }
    r->n_refs = m;
    return m;
}

/* 符号是否在本文件里声明过 `global`（ADR-0092 D3/D4/D5：`..got`/`..plt`/
 * `..sym` 只接受 extern 或声明为 global 的符号，普通局部拒）。 */
static bool sym_is_global_decl(const Asm *a, const char *name) {
    for (size_t i = 0; i < a->n_globals; i++) {
        if (strcmp(a->global_decls[i].name, name) == 0) {
            return true;
        }
    }
    return false;
}

/* `SEG sym`（ADR-0223 D7）：绝对段返回段落常量；可重定位段/外部符号在
 * OMF 下产生段基址重定位（LANG_R_SEG16），被修正字段写 0。其它格式
 * 只能对绝对段求值，否则报 AS282。 */
static bool eval_seg(Asm *a, const LangExpr *e, int64_t *field, bool *has_reloc, const char **name,
                     int *sec_idx, RefAccess acc, uint32_t *reloc_hint) {
    const LangExpr *arg = e->u.unary.operand;
    *field = 0;
    *has_reloc = false;
    *name = NULL;
    *sec_idx = -1;
    if (arg->kind != LANG_EXPR_IDENT) {
        diag_error_c_at("AS282", a->file, e->line, e->col, "SEG requires a symbol");
        return false;
    }
    const char *sname = arg->u.text;
    const LangSymbol *sym = asm_sym_find(a, sname);
    asm_note_ref(a, sname, arg->line, arg->col, acc);
    int sec = -1;
    if (sym && sym->section >= 0) {
        sec = sym->section;
    }
    if (sec < 0) {
        sec = sec_find(a, sname); /* 也接受节名（`SEG .data`） */
    }
    if (sec >= 0 && a->secs[sec].absolute) {
        *field = (int64_t)(a->secs[sec].abs_base >> 4);
        return true;
    }
    bool ext = decl_find(a->extern_decls, a->n_externs, sname);
    if (sec < 0 && !sym && !ext) {
        diag_error_c_at("AS012", a->file, arg->line, arg->col, "undefined symbol '%s'", sname);
        return false;
    }
    if (!reloc_hint || a->format != LANG_FMT_OMF) {
        diag_error_c_at("AS282", a->file, e->line, e->col,
                        "SEG requires an absolute segment or OMF output");
        return false;
    }
    if (sym && sym->section >= 0) {
        *name = a->secs[sym->section].name;
        *sec_idx = sym->section;
    } else if (sec >= 0) {
        *name = a->secs[sec].name;
        *sec_idx = sec;
    } else {
        *name = sname;
        *sec_idx = -1;
    }
    *has_reloc = true;
    /* 组基址只有 16 位形式；普通段/外部符号在 32 位节走 LOC=13
     * （ADR-0230）。字段宽度由发射层裁决。 */
    bool is_group = sym && sym->section == LANG_SEC_GROUP;
    *reloc_hint = (!is_group && a->bits == 32) ? LANG_R_SEG32 : LANG_R_SEG16;
    return true;
}

/* 求值写入表达式（elf64 第二趟）：产出字段常量值与至多一个重定位
 * 目标。*name 指向表达式原文或节名（调用方复制）；*sec_idx == -1 为
 * 普通/外部符号，>= 0 为 SECTION 符号。 */
bool eval_write(Asm *a, const LangExpr *e, int64_t *field, bool *has_reloc, const char **name,
                int *sec_idx, RefAccess acc, bool pc_rel, const char **wrt, uint32_t *reloc_hint) {
    if (reloc_hint) {
        *reloc_hint = 0;
    }
    if (wrt) {
        *wrt = NULL;
    }
    if (e->kind == LANG_EXPR_UNARY && strcmp(e->u.unary.op, "seg") == 0) {
        return eval_seg(a, e, field, has_reloc, name, sec_idx, acc, reloc_hint);
    }
    SymRefs r;
    if (!asm_eval_refs(a, e, &r, acc)) {
        return false;
    }
    int n = refs_merge(&r);
    *field = r.value;
    *has_reloc = false;
    if (wrt) {
        *wrt = NULL;
    }
    if (r.wrt && !nasm_wrt_check(a, r.wrt, e->line, e->col)) {
        return false;
    }
    if (r.wrt && pc_rel && wrt_kind(r.wrt) == WRT_KIND_GOTPC) {
        /* PC 相对上下文（rip-relative 内存、call/jmp，ADR-0090 D3）：NASM
         * 只接受**裸外部符号**——常量偏移报 “invalid access to an external
         * symbol”，本文件定义的符号会让 NASM 自身 panic，两者都不纳入
         * 兼容面。ELF32 则完全没有 PC 相对的 GOT 重定位类型。 */
        if (a->format == LANG_FMT_ELF32) {
            diag_error_c_at("AS256", a->file, e->line, e->col,
                            "'wrt ..gotpc' cannot produce PC-relative GOT "
                            "references in elf32");
            return false;
        }
        const LangSymbol *ls =
            (n == 1 && !r.refs[0].is_section) ? lang_symtab_find(&a->syms, r.refs[0].name) : NULL;
        if (n != 1 || r.refs[0].coef != 1 || r.value != 0 || r.refs[0].is_section ||
            (ls && ls->section >= 0)) {
            diag_error_c_at("AS256", a->file, e->line, e->col,
                            "'wrt ..gotpc' in a PC-relative operand requires "
                            "a plain external symbol");
            return false;
        }
    }
    if (n == 0) {
        /* 纯常量：NASM 接受 `dd 5 wrt ..gotpc` 并忽略修饰（实测），
         * 这里同样按常量写出，不留下拉修饰。 */
        return true;
    }
    if (n > 2) {
        diag_error_c_at("AS016", a->file, e->line, e->col,
                        "too many symbol references in expression");
        return false;
    }
    if (n == 2) {
        int64_t c0 = r.refs[0].coef, c1 = r.refs[1].coef;
        if ((c0 == 1 && c1 == -1) || (c0 == -1 && c1 == 1)) {
            /* 唯一消解语境：同节标签差（含 `$` 与同节标签之差） */
            const LangSymbol *s0 =
                r.refs[0].is_section ? NULL : lang_symtab_find(&a->syms, r.refs[0].name);
            const LangSymbol *s1 =
                r.refs[1].is_section ? NULL : lang_symtab_find(&a->syms, r.refs[1].name);
            int sec0 = r.refs[0].is_section ? sec_current(a) : (s0 ? s0->section : -1);
            int sec1 = r.refs[1].is_section ? sec_current(a) : (s1 ? s1->section : -1);
            if (sec0 < 0 || sec1 < 0 || sec0 != sec1) {
                diag_error_c_at("AS017", a->file, e->line, e->col,
                                "symbol difference requires both symbols to "
                                "be defined in the same section");
                return false;
            }
            *field = 0;
            if (!asm_eval(a, e, field, acc)) { /* 全量解析（同节，必可求值） */
                return false;
            }
            return true;
        }
        diag_error_c_at("AS018", a->file, e->line, e->col,
                        "sum of symbol references is not supported");
        return false;
    }
    /* n == 1 */
    const SymRef *x = &r.refs[0];
    if (x->coef == 0) {
        return true; /* 如 sym - sym：消解为常量 */
    }
    if (x->coef != 1 && x->coef != -1) {
        diag_error_c_at("AS019", a->file, e->line, e->col,
                        "unsupported symbol reference combination");
        return false;
    }
    /* 组名（ADR-0223 D9）：只能作 16 位段值（`mov r16, group` / `dw
     * group`），产出段基址修正；其余上下文（如内存基址）报 AS282。 */
    if (x->coef == 1 && !x->is_section && r.value == 0) {
        const LangSymbol *gs = lang_symtab_find(&a->syms, x->name);
        if (gs && gs->section == LANG_SEC_GROUP) {
            if (a->format != LANG_FMT_OMF || !reloc_hint) {
                diag_error_c_at("AS282", a->file, e->line, e->col,
                                "group '%s' can only be used as a 16-bit "
                                "segment value",
                                x->name);
                return false;
            }
            *field = 0;
            *has_reloc = true;
            *name = x->name;
            *sec_idx = -1;
            *reloc_hint = LANG_R_SEG16;
            return true;
        }
    }
    int wk = r.wrt ? wrt_kind(r.wrt) : WRT_KIND_NONE;
    if (wk == WRT_KIND_GOT || wk == WRT_KIND_PLT || wk == WRT_KIND_SYM) {
        /* ADR-0092 D3–D5：三者都要求符号级重定位，普通局部没有全局符号
         * 条目（NASM 报 “unable to find a suitable global symbol”）。 */
        const LangSymbol *ls = x->is_section ? NULL : lang_symtab_find(&a->syms, x->name);
        bool ext = !x->is_section && (!ls || ls->section < 0) &&
                   decl_find(a->extern_decls, a->n_externs, x->name);
        bool glob = !x->is_section && sym_is_global_decl(a, x->name);
        if (x->coef != 1 || (!ext && !glob)) {
            diag_error_c_at("AS256", a->file, e->line, e->col,
                            "'wrt %s' requires a plain external or global "
                            "symbol",
                            r.wrt);
            return false;
        }
        if (wk != WRT_KIND_SYM && r.value != 0) {
            diag_error_c_at("AS256", a->file, e->line, e->col,
                            "'wrt %s' requires a symbol without a constant "
                            "offset",
                            r.wrt);
            return false;
        }
    }
    *field = r.value + x->coef * x->contrib;
    *has_reloc = true;
    /* NASM 的加数口径（ADR-0074 D3）：引用**本文件定义的局部符号**时，
     * 重定位打到符号所在节的节符号上，字段里写符号的节内偏移。链接结果
     * 完全相同（S_section + offset = S_symbol），但字段字节与 NASM 一致
     * ——tatum 原先字段恒 0、重定位打符号本身，语料里每个绝对引用都会
     * 差 4 字节。全局符号与 extern 仍打符号本身：链接期可被插入/替换。 */
    /* 判据不是「局部还是全局」，而是「本文件里有没有定义」：NASM 的 ELF
     * 后端按**段**发重定位（outelf.c: elf_add_reloc 只认 segment），符号
     * 只要在本文件里定义过就落到节符号 + 节内偏移，只有 extern 才打符号
     * 本身。用 global 声明当判据会让 `global tbl` 的引用差 4 字节
     * （jchuff-sse2 的 `_jpeg_nbits_table` 实测）。 */
    if (a->nasm && !pc_rel && x->coef == 1 && !x->is_section && wk != WRT_KIND_GOT &&
        wk != WRT_KIND_PLT && wk != WRT_KIND_SYM) {
        const LangSymbol *ls = lang_symtab_find(&a->syms, x->name);
        if (ls && ls->section >= 0) {
            *field = r.value + (int64_t)ls->offset;
            *name = a->secs[ls->section].name;
            *sec_idx = ls->section;
            if (wrt) {
                *wrt = r.wrt;
            }
            return true;
        }
    }
    *name = x->is_section ? a->secs[sec_current(a)].name : x->name;
    *sec_idx = x->is_section ? sec_current(a) : -1;
    if (wrt) {
        *wrt = r.wrt;
    }
    return true;
}

/* 数据宽度 -> 绝对重定位类型（db/dw/dd/dq）。 */
uint32_t reloc_type_for_width(int w) {
    switch (w) {
    case 1:
        return LANG_R_X86_64_8;
    case 2:
        return LANG_R_X86_64_16;
    case 4:
        return LANG_R_X86_64_32;
    default:
        return LANG_R_X86_64_64;
    }
}

/* 该格式是否支持这种内部重定位类型（ADR-0045 D4 / ADR-0047 D5）。
 *
 * 这里是**唯一关口**：所有重定位都经 reloc_add，格式不支持的类型必须
 * 在发射期就报错——放到 writer 里报会丢掉源码位置，而放到各发射点自查
 * 则是「新增发射点必漏」的老问题（ADR-0041 同一教训）。
 * 返回 false 时已报错。 */
static bool reloc_type_supported(Asm *a, uint32_t type, int line, int col) {
    bool narrow = type == LANG_R_X86_64_8 || type == LANG_R_X86_64_16;
    int wbits = type == LANG_R_X86_64_8 ? 8 : 16;

    /* 段基址修正只有 OMF 能表达（ADR-0223 D7、ADR-0230）：16 位字段与
     * 32 位字段各对应一种内部类型。 */
    if (type == LANG_R_SEG16 || type == LANG_R_SEG32) {
        /* 16 位基址在 16/32 位节都合法；32 位基址只属于 32 位节。 */
        if (a->format == LANG_FMT_OMF && (type != LANG_R_SEG32 || a->bits == 32)) {
            return true;
        }
        diag_error_c_at("AS282", a->file, line, col, "'SEG' requires %d-bit OMF output",
                        type == LANG_R_SEG32 ? 32 : 16);
        return false;
    }

    /* 远指针重定位（ADR-0229）：只有 OMF 能表达，且节位宽必须与
     * FAR16/FAR32 对应。 */
    if (type == LANG_R_FAR16 || type == LANG_R_FAR32) {
        if (a->format == LANG_FMT_OMF && (type == LANG_R_FAR32) == (a->bits == 32)) {
            return true;
        }
        diag_error_c_at("AS020", a->file, line, col,
                        "far pointer relocation requires -f omf with a "
                        "matching %d-bit segment",
                        type == LANG_R_FAR32 ? 32 : 16);
        return false;
    }

    /* OMF 承载 16 位段内偏移、近 call/jmp 的 PC 相对修正（ADR-0223
     * D2/D3），32 位节另外承载 32 位绝对/自相对修正（ADR-0224 D6）。
     * 其余类型没有 OMF 表达方式，在发射期就拒收。 */
    if (a->format == LANG_FMT_OMF) {
        bool ok16 = type == LANG_R_X86_64_16 || type == LANG_R_X86_64_PLT32;
        bool ok32 = type == LANG_R_X86_64_32 || type == LANG_R_X86_64_32S ||
                    type == LANG_R_X86_64_16 || type == LANG_R_X86_64_PLT32;
        if (a->bits == 32 ? ok32 : ok16) {
            return true;
        }
        int w = type == LANG_R_X86_64_8                                   ? 8
                : type == LANG_R_X86_64_16                                ? 16
                : (type == LANG_R_X86_64_32 || type == LANG_R_X86_64_32S) ? 32
                                                                          : 64;
        diag_error_c_at("AS020", a->file, line, col,
                        "OMF (omf) has no %d-bit relocation in %d-bit mode; "
                        "use 16-bit fields, 32-bit fields or near call/jmp",
                        w, a->bits);
        return false;
    }

    /* `wrt ..gotpc` 的两种类型只有 ELF 有（ADR-0090 D4）。ELF64 两种都认，
     * ELF32 只认 GOTPC32（映射成 R_386_GOTPC）；PC 相对的 GOTPCREL 在
     * eval_write 里已按格式拒收，这里的兜底只为守住唯一关口。 */
    if (type == LANG_R_X86_64_GOTPC32 || type == LANG_R_X86_64_GOTPCREL) {
        if (a->format == LANG_FMT_ELF64) {
            return true;
        }
        if (a->format == LANG_FMT_ELF32 && type == LANG_R_X86_64_GOTPC32) {
            return true;
        }
        diag_error_c_at("AS256", a->file, line, col,
                        "'wrt ..gotpc' is only available in elf32/elf64");
        return false;
    }

    /* ADR-0283 D5: `wrt ..tpoff` (TPOFF32) is ELF64-only. */
    if (type == LANG_R_X86_64_TPOFF32) {
        if (a->format == LANG_FMT_ELF64) {
            return true;
        }
        diag_error_c_at("AS020", a->file, line, col,
                        "'wrt ..tpoff' is only available in elf64 output");
        return false;
    }

    if (type == LANG_R_X86_64_GOT32 || type == LANG_R_X86_64_GOT64 ||
        type == LANG_R_X86_64_GOTOFF64 || type == LANG_R_ELF32_PLT32 ||
        type == LANG_R_ELF32_GOTOFF) {
        /* `wrt ..got`/`..plt`/`..gotoff` 的新增类型（ADR-0092 D7）。格式
         * 白名单在这里兜底；具体上下文与宽度已由 wrt_field 裁决。 */
        bool ok = (a->format == LANG_FMT_ELF64 && type != LANG_R_ELF32_PLT32 &&
                   type != LANG_R_ELF32_GOTOFF) ||
                  (a->format == LANG_FMT_ELF32 && type != LANG_R_X86_64_GOT64 &&
                   type != LANG_R_X86_64_GOTOFF64);
        if (ok) {
            return true;
        }
        diag_error_c_at(
            "AS256", a->file, line, col, "this 'wrt' relocation is only available in %s",
            (type == LANG_R_X86_64_GOT64 || type == LANG_R_X86_64_GOTOFF64) ? "elf64" : "elf32");
        return false;
    }

    if (a->format == LANG_FMT_WIN64 && narrow) {
        /* COFF AMD64 只有 32/64 位重定位 */
        diag_error_c_at("AS020", a->file, line, col,
                        "COFF (win64) has no %d-bit relocation; widen "
                        "the field or use -f elf64",
                        wbits);
        return false;
    }
    if (a->format == LANG_FMT_WIN32 && narrow) {
        /* COFF i386 同样只有 32 位重定位（ADR-0048 D5） */
        diag_error_c_at("AS020", a->file, line, col,
                        "COFF (win32) has no %d-bit relocation; widen "
                        "the field or use -f elf32",
                        wbits);
        return false;
    }
    if (a->format == LANG_FMT_MACHO64) {
        if (narrow) {
            diag_error_c_at("AS020", a->file, line, col,
                            "Mach-O (macho64) has no %d-bit relocation; widen "
                            "the field or use -f elf64",
                            wbits);
            return false;
        }
        if (type == LANG_R_X86_64_32 || type == LANG_R_X86_64_32S) {
            /* ld64 拒绝 32 位绝对地址（64 位镜像里不可链接） */
            diag_error_c_at("AS021", a->file, line, col,
                            "Mach-O (macho64) has no 32-bit absolute "
                            "relocation; use a 64-bit absolute or "
                            "RIP-relative form");
            return false;
        }
    }
    if (lang_fmt_is_obj32(a->format)) {
        /* 32 位格式一整套重定位里没有 64 位类型：`dq sym` 无法表达
         * （NASM 只发一条 32 位重定位并警告零扩展，本实现拒收，
         * ADR-0048 D4）。 */
        if (type == LANG_R_X86_64_64) {
            diag_error_c_at("AS022", a->file, line, col,
                            "%s has no 64-bit relocation; use 'dd' or a "
                            "64-bit output format",
                            lang_fmt_name(a->format));
            return false;
        }
    }
    return true;
}

/* 记录重定位（仅对象格式第二趟）。offset 为字段在节内的起始偏移。
 * line/col 只用于「该格式不支持此类型」的诊断。 */
bool reloc_add(Asm *a, int sec, uint32_t off, uint32_t type, const char *name, int sec_idx,
               int64_t addend, int line, int col) {
    if (!reloc_type_supported(a, type, line, col)) {
        return false;
    }
    Section *s = &a->secs[sec];
    if (s->n_relocs == s->cap_relocs) {
        size_t ncap = s->cap_relocs ? s->cap_relocs * 2 : 8;
        s->relocs = (AsmReloc *)xrealloc(s->relocs, ncap * sizeof *s->relocs);
        s->cap_relocs = ncap;
    }
    AsmReloc *r = &s->relocs[s->n_relocs++];
    r->offset = off;
    r->type = type;
    r->addend = addend;
    r->name = (char *)xmalloc(strlen(name) + 1);
    strcpy(r->name, name);
    r->sec_idx = sec_idx;
    return true;
}

/* 判断表达式是否引用符号：引用时第一趟无法求值，只能按最宽形式估计。
 * `equ` 常量是纯数值（ADR-0074 D3），不算符号——否则 `dq SIZE` 一类会
 * 被当成待重定位的量，产出与 NASM 不同的字节。 */
bool expr_has_symbol(const Asm *a, const LangExpr *e) {
    switch (e->kind) {
    case LANG_EXPR_IDENT: {
        if (strcmp(e->u.text, "__BITS__") == 0) {
            return false;
        }
        int64_t cv;
        return !asm_equ_find(a, e->u.text, &cv);
    }
    case LANG_EXPR_CALL:
        if (e->u.call.ns == NULL && !e->u.call.chained &&
            (strcmp(e->u.call.name, "cpu_has") == 0 || strcmp(e->u.call.name, "sym_kind") == 0)) {
            return false;
        }
        return true;
    case LANG_EXPR_CURRENT:
    case LANG_EXPR_SECBASE:
        return true;
    case LANG_EXPR_WRT:
        /* 修饰不影响「是否引用符号」（ADR-0090）：第一趟仍要按最宽形式
         * 估长度，漏掉这一支会让 `mov eax,[sym wrt ..gotpc]` 两趟不等长。 */
        return expr_has_symbol(a, e->u.wrt.expr);
    case LANG_EXPR_UNARY:
        return expr_has_symbol(a, e->u.unary.operand);
    case LANG_EXPR_BINARY:
        return expr_has_symbol(a, e->u.binary.lhs) || expr_has_symbol(a, e->u.binary.rhs);
    default:
        return false;
    }
}

/* 值域判断：signed_only 为真时要求可表示为有符号 bits 位。 */
bool value_fits(int64_t v, int bits, bool signed_only) {
    if (bits >= 64) {
        return true;
    }
    int64_t lim = (int64_t)1 << (bits - 1);
    if (v < -lim) {
        return false;
    }
    if (v < 0) {
        return true;
    }
    if (signed_only) {
        return v < lim;
    }
    uint64_t hi = (1ULL << bits) - 1;
    return (uint64_t)v <= hi;
}

/* 位移字段（disp16）是按**位宽**解释的无符号量：`0xE876` 与 `-0x178A`
   是同一串字节 `76 E8`，两种写法都该接受。只用于「整个字段被原样写入」
   的位置；disp8 与立即数仍走 value_fits(..., true) —— 它们要么按符号
   扩展、要么靠值域决定编码宽度，语义不同。（BUG-016 / TC-011） */
bool disp_fits(int64_t v, int bits) {
    return value_fits(v, bits, true) || value_fits(v, bits, false);
}

/* imm8 符号扩展可达（ADR-0025 D2）。`6A`/`83`/`6B` 的 imm8 会被**符号
   扩展**到操作数宽度，所以按补码写的立即数（`0xFFFF` = -1、`0xFF80`
   = -128）同样放得进那个字节——`value_fits(v, 8, true)` 只认 -128..127，
   会把它们判成不可用。判据是两条同时成立：
     ① `disp_fits(v, wb * 8)`：原值必须落在目标宽度内。这条保证超宽
        立即数仍然报错（`push 0x10000` 在 bits 16），不给 NASM 那种
        静默截断留口子。
     ② 截断到 `wb` 字节后的值与「低 8 位符号扩展」相等。
   `wb = width`（上限 8 字节）：符号扩展的目标就是**操作数宽度**。
   长模式的 `and rax, 0xFFFFFFFF` 因此判为不可用（`83 E0 FF` 是与 -1
   做与、不是与 0x00000000FFFFFFFF，产物语义与源码不同）；而 `-1`
   这类按补码写的负数仍放得进 imm8。width 单位为**字节**；为 0
   （未推导出操作数宽度，如纯立即数形式）时退回严格 8 位判据。 */
bool imm8_ext_fits(int64_t v, int width) {
    if (width <= 0) {
        return value_fits(v, 8, true);
    }
    int wb = width > 8 ? 8 : width;
    uint64_t mask = (wb >= 8) ? ~(uint64_t)0 : ((1ULL << (wb * 8)) - 1);
    if (wb < 8 && !disp_fits(v, wb * 8)) {
        return false;
    }
    uint64_t t = (uint64_t)v & mask;
    int64_t ext = (int64_t)(((t & 0xFF) ^ 0x80) - 0x80);
    return t == ((uint64_t)ext & mask);
}

/* imm8/iz 类立即数的目标操作数宽度（字节）。优先用匹配阶段推导出的
   操作数宽度；没有寄存器或内存操作数可供推导时（`push imm` 的
   `68`/`6A` 只有立即数一个操作数）取模式默认：bits 16 → 2 字节、
   bits 32/64 → 4 字节（长模式的 `68` 是 imm32，ADR-0025 D3）。 */
int imm_target_width(const Asm *a, int gw) {
    if (gw > 0) {
        return gw;
    }
    return a->bits == 16 ? 2 : 4;
}

/* 第一趟遇到符号引用时以 0 占位，第二趟才真正求值。 */
bool eval_maybe_symbol(Asm *a, const LangExpr *e, int64_t *out, RefAccess acc) {
    if (a->pass == 1 && e && expr_has_symbol(a, e)) {
        *out = 0;
        return true;
    }
    if (!e) {
        *out = 0;
        return true;
    }
    return asm_eval(a, e, out, acc);
}

/* 第二趟做值域检查；第一趟只确定编码长度。
 *
 * 越界策略分两档（ADR-0068 D2/D3）：这里是 **A 族**（字段宽度固定、
 * 截断即语义）。warn 档报 AS241 并返回 true——字节由调用点按写死的
 * 字段宽度截断（`put_le`/`put8` 只取低位），写出的确实是同一个数的
 * 低位；默认档仍报 AS023 拒收。**B 族**（值域参与形式选择）不经过
 * 这里，恒为错误。 */
bool check_value(Asm *a, int64_t v, int bits, bool signed_only, int line, int col,
                 const char *what) {
    if (a->pass != 2) {
        return true;
    }
    if (!value_fits(v, bits, signed_only)) {
        int mode = a->warn_overflow >= 0 ? a->warn_overflow : (a->number_overflow ? 1 : 2);
        if (mode == 2) {
            diag_error_c_at("AS023", a->file, line, col, "value %" PRId64 " out of range for %s", v,
                            what);
            return false;
        }
        if (mode == 1) {
            diag_warn_c_at("AS241", a->file, line, col,
                           "value %" PRId64 " out of range for %s, truncated "
                           "to %d bits",
                           v, what, bits);
        }
        return true;
    }
    return true;
}

/* ================================================================
 * #assert evaluation after the final layout (ADR-0250 D3/D4)
 * ================================================================ */

/* String side of an assertion comparison: returns 1 when the expression is
 * string-valued (decoded literal, __SECTION__, section_of), 0 when it is not,
 * -1 on error. The caller frees *out. */
static int assert_string_value(Asm *a, const LangExpr *e, char **out) {
    *out = NULL;
    if (e->kind == LANG_EXPR_STRING) {
        LangTok t;
        t.kind = LANG_TOK_STRING;
        t.text = e->u.text;
        t.line = e->line;
        t.col = e->col;
        unsigned char *bytes = NULL;
        size_t n = 0;
        char quote = 0;
        if (!decode_quoted(a, &t, &bytes, &n, &quote)) {
            return -1;
        }
        if (quote != '"') {
            free(bytes);
            diag_error_c_at("EX070", a->file, e->line, e->col,
                            "string comparison in '#assert' requires double-quoted strings");
            return -1;
        }
        char *s = (char *)xmalloc(n + 1);
        if (n > 0) {
            memcpy(s, bytes, n);
        }
        s[n] = '\0';
        free(bytes);
        *out = s;
        return 1;
    }
    if (e->kind == LANG_EXPR_IDENT && strcmp(e->u.text, "__SECTION__") == 0) {
        const char *name = intro_section_name(a, a->assert_sec);
        size_t len = strlen(name);
        char *s = (char *)xmalloc(len + 1);
        memcpy(s, name, len + 1);
        *out = s;
        return 1;
    }
    if (e->kind == LANG_EXPR_IDENT && strcmp(e->u.text, "__CPU__") == 0) {
        const char *name = a->cpu_name;
        size_t len = strlen(name);
        char *s = (char *)xmalloc(len + 1);
        memcpy(s, name, len + 1);
        *out = s;
        return 1;
    }
    if (e->kind == LANG_EXPR_IDENT && strcmp(e->u.text, "__FORMAT__") == 0) {
        const char *name = tatum_format_name(a->format);
        size_t len = strlen(name);
        char *s = (char *)xmalloc(len + 1);
        memcpy(s, name, len + 1);
        *out = s;
        return 1;
    }
    if (e->kind == LANG_EXPR_CALL && e->u.call.ns == NULL && !e->u.call.chained &&
        strcmp(e->u.call.name, "section_of") == 0) {
        if (e->u.call.n_args != 1 || e->u.call.args[0]->kind != LANG_EXPR_IDENT) {
            diag_error_c_at("EX024", a->file, e->line, e->col,
                            "section_of() expects one identifier");
            return -1;
        }
        const char *name = e->u.call.args[0]->u.text;
        const char *secname = "";
        int64_t dummy = 0;
        if (!asm_equ_find(a, name, &dummy) && !decl_find(a->extern_decls, a->n_externs, name)) {
            const LangSymbol *sym = asm_sym_find(a, name);
            if (sym && sym->section >= 0 && (size_t)sym->section < a->n_secs) {
                secname = a->secs[sym->section].name;
            }
        }
        size_t len = strlen(secname);
        char *s = (char *)xmalloc(len + 1);
        memcpy(s, secname, len + 1);
        *out = s;
        return 1;
    }
    return 0;
}

/* Assertion evaluator: adds string equality and short-circuit logic on top of
 * the numeric assembly evaluator (asm_eval). */
static bool assert_eval(Asm *a, const LangExpr *e, int64_t *out) {
    if (e->kind == LANG_EXPR_UNARY && strcmp(e->u.unary.op, "!") == 0) {
        int64_t v = 0;
        if (!assert_eval(a, e->u.unary.operand, &v)) {
            return false;
        }
        *out = v == 0 ? 1 : 0;
        return true;
    }
    if (e->kind == LANG_EXPR_BINARY) {
        const char *op = e->u.binary.op;
        if (strcmp(op, "&&") == 0 || strcmp(op, "||") == 0) {
            int64_t l = 0, r = 0;
            if (!assert_eval(a, e->u.binary.lhs, &l)) {
                return false;
            }
            if (strcmp(op, "&&") == 0 && l == 0) {
                *out = 0;
                return true;
            }
            if (strcmp(op, "||") == 0 && l != 0) {
                *out = 1;
                return true;
            }
            if (!assert_eval(a, e->u.binary.rhs, &r)) {
                return false;
            }
            *out = r != 0 ? 1 : 0;
            return true;
        }
        if (strcmp(op, "==") == 0 || strcmp(op, "!=") == 0) {
            char *ls = NULL, *rs = NULL;
            int lk = assert_string_value(a, e->u.binary.lhs, &ls);
            if (lk < 0) {
                return false;
            }
            int rk = assert_string_value(a, e->u.binary.rhs, &rs);
            if (rk < 0) {
                free(ls);
                return false;
            }
            if (lk || rk) {
                if (lk != rk) {
                    free(ls);
                    free(rs);
                    diag_error_c_at("EX070", a->file, e->line, e->col,
                                    "string-valued introspection can only be compared with "
                                    "another string");
                    return false;
                }
                bool eq = strcmp(ls, rs) == 0;
                *out = (strcmp(op, "==") == 0) ? (eq ? 1 : 0) : (eq ? 0 : 1);
                free(ls);
                free(rs);
                return true;
            }
            free(ls);
            free(rs);
        }
    }
    return asm_eval(a, e, out, REF_ACC_ADDR);
}

bool asm_assert_cond(Asm *a, const LangTok *v, size_t n, const char *msg, int line, int col) {
    LangExpr *e = NULL;
    if (!asm_parse_expr(a, v, n, &e)) {
        return false;
    }
    int64_t val = 0;
    bool ok = assert_eval(a, e, &val);
    lang_expr_free(e);
    if (!ok) {
        return false;
    }
    if (val != 0) {
        return true;
    }
    size_t mlen = msg ? strlen(msg) : 0;
    if (mlen >= 2 && msg[0] == '"' && msg[mlen - 1] == '"') {
        size_t inner = mlen - 2;
        char *txt = (char *)xmalloc(inner + 32);
        snprintf(txt, inner + 32, "assertion failed: %.*s", (int)inner, msg + 1);
        diag_error_c_at("EX071", a->file, line, col, "%s", txt);
        free(txt);
    } else {
        diag_error_c_at("EX071", a->file, line, col, "assertion failed");
    }
    return false;
}

bool asm_eval_asserts(Asm *a, const LangIr *ir) {
    const char *primary = a->file;
    bool ok = true;
    for (size_t i = 0; i < ir->n; i++) {
        const LangIrStmt *s = &ir->v[i];
        if (!s->is_assert) {
            continue;
        }
        if (a->failed_stmt && a->failed_stmt[i]) {
            continue;
        }
        a->file = s->file ? s->file : primary;
        lang_exp_set_active(ir, s->exp_id);
        a->in_assert = true;
        a->assert_sec = s->assert_sec;
        a->assert_off = s->assert_off;
        if (!asm_assert_cond(a, s->v, s->n, s->assert_msg, s->line, s->col)) {
            ok = false;
        }
        a->in_assert = false;
        lang_exp_set_active(NULL, 0);
        if (diag_over_limit()) {
            break;
        }
    }
    a->file = primary;
    return ok;
}
