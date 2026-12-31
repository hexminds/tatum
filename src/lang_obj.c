/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "lang_obj_internal.h"

#include "alloc.h"

/* lang_obj.c: IR 构造/释放与 flat binary 拼接。 */

void *obj_xmalloc(size_t n) { return tatum_xmalloc(n); }

static void *obj_xrealloc(void *p, size_t n) { return tatum_xrealloc(p, n); }

void lang_obj_init(LangObj *obj) { memset(obj, 0, sizeof *obj); }

void lang_obj_free(LangObj *obj) {
    for (size_t i = 0; i < obj->n_secs; i++) {
        LangObjSection *s = &obj->secs[i];
        free(s->name);
        sbuf_free(&s->bytes);
        free(s->relocs);
    }
    free(obj->secs);
    for (size_t i = 0; i < obj->n_syms; i++) {
        free(obj->syms[i].name);
    }
    free(obj->syms);
    for (size_t i = 0; i < obj->n_groups; i++) {
        free(obj->groups[i].name);
        free(obj->groups[i].secs);
    }
    free(obj->groups);
    free(obj->coff_debug_file);
    memset(obj, 0, sizeof *obj);
}

int lang_obj_add_section(LangObj *obj, const char *name) {
    if (obj->n_secs == obj->cap_secs) {
        size_t ncap = obj->cap_secs ? obj->cap_secs * 2 : 8;
        obj->secs = (LangObjSection *)obj_xrealloc(obj->secs, ncap * sizeof *obj->secs);
        obj->cap_secs = ncap;
    }
    LangObjSection *s = &obj->secs[obj->n_secs];
    memset(s, 0, sizeof *s);
    s->name = (char *)obj_xmalloc(strlen(name) + 1);
    strcpy(s->name, name);
    s->type = LANG_SEC_PROGBITS;
    s->flags = ELF64_SHF_ALLOC;
    s->align = 1;
    sbuf_init(&s->bytes);
    return (int)obj->n_secs++;
}

size_t lang_obj_add_sym(LangObj *obj, const char *name, int section, uint64_t offset, bool global,
                        bool section_sym) {
    if (obj->n_syms == obj->cap_syms) {
        size_t ncap = obj->cap_syms ? obj->cap_syms * 2 : 8;
        obj->syms = (LangObjSym *)obj_xrealloc(obj->syms, ncap * sizeof *obj->syms);
        obj->cap_syms = ncap;
    }
    LangObjSym *s = &obj->syms[obj->n_syms];
    s->name = (char *)obj_xmalloc(strlen(name) + 1);
    strcpy(s->name, name);
    s->section = section;
    s->offset = offset;
    s->global = global;
    s->section_sym = section_sym;
    s->sym_type = LANG_SYM_NOTYPE;
    /* ADR-0093 D4：bind 默认由 global 派生；vis/private_extern 由声明覆盖。 */
    s->bind = global ? LANG_BIND_GLOBAL : LANG_BIND_LOCAL;
    s->vis = LANG_VIS_DEFAULT;
    s->private_extern = false;
    s->common = false;
    s->common_size = 0;
    s->common_align = 0;
    return obj->n_syms++;
}

int lang_obj_add_group(LangObj *obj, const char *name) {
    if (obj->n_groups == obj->cap_groups) {
        size_t ncap = obj->cap_groups ? obj->cap_groups * 2 : 4;
        obj->groups = (LangObjGroup *)obj_xrealloc(obj->groups, ncap * sizeof *obj->groups);
        obj->cap_groups = ncap;
    }
    LangObjGroup *g = &obj->groups[obj->n_groups];
    memset(g, 0, sizeof *g);
    g->name = (char *)obj_xmalloc(strlen(name) + 1);
    strcpy(g->name, name);
    return (int)obj->n_groups++;
}

void lang_obj_group_add_sec(LangObj *obj, int group, int sec) {
    LangObjGroup *g = &obj->groups[group];
    for (size_t i = 0; i < g->n_secs; i++) {
        if (g->secs[i] == sec) {
            return;
        }
    }
    if (g->n_secs == g->cap_secs) {
        size_t ncap = g->cap_secs ? g->cap_secs * 2 : 4;
        g->secs = (int *)obj_xrealloc(g->secs, ncap * sizeof *g->secs);
        g->cap_secs = ncap;
    }
    g->secs[g->n_secs++] = sec;
}

void lang_obj_set_debug_file(LangObj *obj, const char *name) {
    free(obj->coff_debug_file);
    obj->coff_debug_file = NULL;
    if (name && name[0]) {
        obj->coff_debug_file = (char *)obj_xmalloc(strlen(name) + 1);
        strcpy(obj->coff_debug_file, name);
    }
}

void lang_obj_add_reloc(LangObj *obj, int sec, uint32_t offset, uint32_t type, int64_t addend,
                        uint32_t sym) {
    LangObjSection *s = &obj->secs[sec];
    if (s->n_relocs == s->cap_relocs) {
        size_t ncap = s->cap_relocs ? s->cap_relocs * 2 : 4;
        s->relocs = (LangObjReloc *)obj_xrealloc(s->relocs, ncap * sizeof *s->relocs);
        s->cap_relocs = ncap;
    }
    LangObjReloc *r = &s->relocs[s->n_relocs++];
    r->offset = offset;
    r->type = type;
    r->addend = addend;
    r->sym = sym;
}

uint64_t align_up(uint64_t v, uint64_t a) { return (v + a - 1) / a * a; }

void lang_obj_write_bin_offsets(const LangObj *obj, SBuf *out, size_t *sec_out_off) {
    if (sec_out_off) {
        for (size_t i = 0; i < obj->n_secs; i++) {
            sec_out_off[i] = (size_t)-1;
        }
    }
    if (!obj->bin_section_align) {
        for (size_t i = 0; i < obj->n_secs; i++) {
            const LangObjSection *s = &obj->secs[i];
            if (s->bytes.len > 0) {
                if (sec_out_off) {
                    sec_out_off[i] = out->len;
                }
                sbuf_putn(out, s->bytes.data, s->bytes.len);
            }
        }
        return;
    }

    /* ADR-0082 D4：NASM bin 的节间零填充。 */
    uint64_t addr = obj->org_base; /* 文件游标：最后真正写出的字节末尾 */
    uint64_t pend = obj->org_base; /* 布局游标：含零长节的对齐结果 */
    bool first = true;
    for (size_t i = 0; i < obj->n_secs; i++) {
        const LangObjSection *s = &obj->secs[i];
        if (s->type == LANG_SEC_NOBITS) {
            continue;
        }
        uint64_t a = s->align ? s->align : 1;
        uint64_t start_off = (first && !s->align_declared) ? pend : align_up(pend, a);
        if (s->size == 0) {
            pend = start_off;
            first = false;
            continue;
        }
        for (uint64_t pad = start_off - addr; pad > 0; pad--) {
            sbuf_putc(out, 0);
        }
        if (s->bytes.len > 0) {
            if (sec_out_off) {
                sec_out_off[i] = out->len;
            }
            sbuf_putn(out, s->bytes.data, s->bytes.len);
        }
        addr = start_off + s->size;
        pend = addr;
        first = false;
    }
}

void lang_obj_write_bin(const LangObj *obj, SBuf *out) {
    lang_obj_write_bin_offsets(obj, out, NULL);
}
