/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "link_internal.h"

#include "alloc.h"
#include "diag.h"
#include "objfmt/objfmt.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* link_image.c: shared object-image primitives for the linker readers and
 * tatum-nm (TC-420, extracted from link_merge.c): image lifetime, section and
 * symbol registration, debug-symbol and relocation recording. Merge policy
 * (boundary symbol resolution, reflect metadata merge, OMF groups) stays in
 * link_merge.c. */

/* Little-endian read/write helpers shared by the format readers, writers and
 * unit tests (moved from link_pe.c, TC-420; bodies delegate to objfmt,
 * TC-421). */
uint16_t link_rd16(const uint8_t *p) { return objfmt_rd16(p); }
uint32_t link_rd32(const uint8_t *p) { return objfmt_rd32(p); }
uint64_t link_rd64(const uint8_t *p) { return objfmt_rd64(p); }
void link_wr16(uint8_t *p, uint16_t v) { objfmt_wr16(p, v); }
void link_wr32(uint8_t *p, uint32_t v) { objfmt_wr32(p, v); }
void link_wr64(uint8_t *p, uint64_t v) { objfmt_wr64(p, v); }

uint32_t link_align_up(uint32_t v, uint32_t a) {
    if (a == 0) {
        return v;
    }
    return (v + a - 1) / a * a;
}

static char *link_dup(const char *s) { return str_dup(s ? s : ""); }

void link_image_init(LinkImage *img, uint64_t image_base) {
    memset(img, 0, sizeof *img);
    img->image_base = image_base;
    img->lma_base = image_base;
}

void link_image_free(LinkImage *img) {
    if (!img) {
        return;
    }
    for (size_t i = 0; i < img->n_secs; i++) {
        LinkOutSection *s = &img->secs[i];
        free(s->name);
        free(s->data);
        for (size_t r = 0; r < s->n_relocs; r++) {
            free(s->relocs[r].sym);
        }
        free(s->relocs);
    }
    free(img->secs);
    for (size_t i = 0; i < img->n_comdats; i++) {
        free(img->comdats[i].name);
        free(img->comdats[i].data);
    }
    free(img->comdats);
    for (size_t i = 0; i < img->n_got_entries; i++) {
        free(img->got_entries[i].sym);
    }
    free(img->got_entries);
    for (size_t i = 0; i < img->n_syms; i++) {
        free(img->syms[i].name);
    }
    free(img->syms);
    for (size_t i = 0; i < img->n_groups; i++) {
        free(img->groups[i].name);
        free(img->groups[i].secs);
    }
    free(img->groups);
    for (size_t i = 0; i < img->n_imports; i++) {
        free(img->imports[i].dll);
        free(img->imports[i].name);
    }
    free(img->imports);
    for (size_t i = 0; i < img->n_needed; i++) {
        free(img->needed[i]);
    }
    free(img->needed);
    for (size_t i = 0; i < img->n_section_first; i++) {
        free(img->section_first[i]);
    }
    free(img->section_first);
    for (size_t i = 0; i < img->n_keep_section; i++) {
        free(img->keep_section[i]);
    }
    free(img->keep_section);
    link_script_free(img->script);
    for (size_t i = 0; i < img->n_dbg_syms; i++) {
        free(img->dbg_syms[i].name);
    }
    free(img->dbg_syms);
    free(img->tatum_symtab_chunks);
    free(img->tatum_strtab_chunks);
    free(img->bind_data);
    for (size_t i = 0; i < img->n_exports; i++) {
        free(img->exports[i].name);
        free(img->exports[i].internal);
    }
    free(img->exports);
    for (size_t i = 0; i < img->n_dyn_exports; i++) {
        free(img->dyn_exports[i].name);
    }
    free(img->dyn_exports);
    free(img->cv_chunks);
    free(img->cv_lens);
    free(img->dyn_relocs);
    free(img->soname);
    free(img->pe_dll_name);
    memset(img, 0, sizeof *img);
}

int link_section_find_or_add(LinkImage *img, const char *name, uint32_t flags, uint32_t align,
                             bool bss) {
    for (size_t i = 0; i < img->n_secs; i++) {
        if (strcmp(img->secs[i].name, name) == 0) {
            if (align > img->secs[i].align) {
                img->secs[i].align = align;
            }
            img->secs[i].flags |= flags;
            return (int)i;
        }
    }
    if (img->n_secs == img->cap_secs) {
        size_t cap = img->cap_secs ? img->cap_secs * 2 : 8;
        img->secs = (LinkOutSection *)tatum_xrealloc(img->secs, cap * sizeof *img->secs);
        memset(img->secs + img->cap_secs, 0, (cap - img->cap_secs) * sizeof *img->secs);
        img->cap_secs = cap;
    }
    LinkOutSection *s = &img->secs[img->n_secs];
    memset(s, 0, sizeof *s);
    s->name = link_dup(name);
    s->flags = flags;
    s->align = align ? align : 1;
    s->bss = bss;
    return (int)img->n_secs++;
}

/* Record one append to the reflect metadata sections (ADR-0251): chunks
 * are grouped by input object index for link_tatum_merge() to fix name_off. */
static void link_tatum_chunk_add(LinkImage *img, bool strtab, uint32_t base, size_t len) {
    LinkTatumChunk **arr = strtab ? &img->tatum_strtab_chunks : &img->tatum_symtab_chunks;
    size_t *n = strtab ? &img->n_tatum_strtab_chunks : &img->n_tatum_symtab_chunks;
    size_t *cap = strtab ? &img->cap_tatum_strtab_chunks : &img->cap_tatum_symtab_chunks;
    if (*n == *cap) {
        size_t ncap = *cap ? *cap * 2 : 4;
        *arr = (LinkTatumChunk *)tatum_xrealloc(*arr, ncap * sizeof **arr);
        *cap = ncap;
    }
    (*arr)[*n].base = base;
    (*arr)[*n].len = len;
    (*arr)[*n].input = img->n_inputs;
    (*n)++;
}

bool link_section_append(LinkImage *img, int sec, const void *data, size_t len, size_t align) {
    if (sec < 0 || (size_t)sec >= img->n_secs) {
        return false;
    }
    LinkOutSection *s = &img->secs[sec];
    size_t base = (size_t)link_align_up((uint32_t)s->size, align ? (uint32_t)align : 1u);
    if (strcmp(s->name, ".tatum.symtab") == 0) {
        link_tatum_chunk_add(img, false, (uint32_t)base, len);
    } else if (strcmp(s->name, ".tatum.strtab") == 0) {
        link_tatum_chunk_add(img, true, (uint32_t)base, len);
    }
    if (s->bss) {
        s->size = base + len;
        return true;
    }
    if (len == 0) {
        return true;
    }
    size_t need = base + len;
    if (need < base) {
        return false;
    }
    s->data = (uint8_t *)tatum_xrealloc(s->data, need);
    if (s->size < need) {
        memset(s->data + s->size, 0, need - s->size);
    }
    if (data) {
        memcpy(s->data + base, data, len);
    } else {
        memset(s->data + base, 0, len);
    }
    s->size = need;
    return true;
}

/* ADR-0245 D1: reserved names of linker-synthesised boundary symbols;
 * ADR-0251 D3 adds the four reflect metadata boundary names. */
static bool link_synth_name(const LinkImage *img, const char *name) {
    static const char *const names[] = {
        "__image_start",      "__text_start",
        "__text_end",         "__rodata_start",
        "__rodata_end",       "__data_start",
        "__data_end",         "__bss_start",
        "__bss_end",          "_end",
        "__kernel_end",       "__tatum_symtab_start",
        "__tatum_symtab_end", "__tatum_strtab_start",
        "__tatum_strtab_end",
    };
    for (size_t i = 0; i < sizeof names / sizeof names[0]; i++) {
        if (strcmp(name, names[i]) == 0) {
            return true;
        }
    }
    /* --keep-section boundary symbols (ADR-0279 D5). */
    return link_keep_boundary_name(img, name);
}

int link_sym_find(const LinkImage *img, const char *name) {
    if (!img || !name) {
        return -1;
    }
    for (size_t i = 0; i < img->n_syms; i++) {
        if (strcmp(img->syms[i].name, name) == 0) {
            return (int)i;
        }
    }
    return -1;
}

int link_sym_add(LinkImage *img, const char *name, int sec, uint64_t off, int bind, bool strong) {
    int idx = link_sym_find(img, name);
    if (idx >= 0) {
        LinkSym *s = &img->syms[idx];
        if (sec >= 0 || sec == -2) {
            if (s->sec != -1) {
                if (s->strong && strong) {
                    diag_error_c("LK004", "tatum-link", 0, "symbol '%s' is defined more than once",
                                 name);
                    return -1;
                }
                if (strong && !s->strong) {
                    s->sec = sec;
                    s->off = off;
                    s->bind = bind;
                    s->strong = true;
                    s->common = false;
                    s->synth = false; /* 真实定义取代边界候选（ADR-0245 D2） */
                }
            } else {
                s->sec = sec;
                s->off = off;
                s->bind = bind;
                s->strong = strong;
                s->common = false; /* 真实定义取代先前的公共声明 */
                s->synth = false;
            }
        }
        if (bind == 2 && s->bind != 2 && s->sec < 0) {
            s->bind = 2;
        }
        return idx;
    }
    if (img->n_syms == img->cap_syms) {
        size_t cap = img->cap_syms ? img->cap_syms * 2 : 32;
        img->syms = (LinkSym *)tatum_xrealloc(img->syms, cap * sizeof *img->syms);
        memset(img->syms + img->cap_syms, 0, (cap - img->cap_syms) * sizeof *img->syms);
        img->cap_syms = cap;
    }
    LinkSym *s = &img->syms[img->n_syms];
    memset(s, 0, sizeof *s);
    s->name = link_dup(name);
    s->sec = sec;
    s->off = off;
    s->bind = bind;
    s->strong = strong;
    /* 未定义引用先登记为边界候选；无引用的名字不会被解析。 */
    s->synth = sec == -1 && link_synth_name(img, name);
    return (int)img->n_syms++;
}

/* Sections that keep their own names: the --section-first list (ADR-0246 D4)
 * plus reflect metadata sections (ADR-0251, never folded into .rodata/.rdata). */
bool link_sec_is_first(const LinkImage *img, const char *name) {
    if (!name) {
        return false;
    }
    if (strcmp(name, ".tatum.symtab") == 0 || strcmp(name, ".tatum.strtab") == 0) {
        return true;
    }
    for (size_t i = 0; i < img->n_section_first; i++) {
        if (strcmp(img->section_first[i], name) == 0) {
            return true;
        }
    }
    return false;
}

char *link_sym_local_name(unsigned obj_index, unsigned raw_index) {
    char tmp[64];
    snprintf(tmp, sizeof tmp, "@%u.%u", obj_index, raw_index);
    return link_dup(tmp);
}

int link_dbg_sym_add(LinkImage *img, const char *name, int sec, uint64_t off, int bind, int type,
                     uint64_t size) {
    if (img->n_dbg_syms == img->cap_dbg_syms) {
        size_t cap = img->cap_dbg_syms ? img->cap_dbg_syms * 2 : 32;
        img->dbg_syms = (LinkDbgSym *)tatum_xrealloc(img->dbg_syms, cap * sizeof *img->dbg_syms);
        memset(img->dbg_syms + img->cap_dbg_syms, 0,
               (cap - img->cap_dbg_syms) * sizeof *img->dbg_syms);
        img->cap_dbg_syms = cap;
    }
    LinkDbgSym *s = &img->dbg_syms[img->n_dbg_syms];
    memset(s, 0, sizeof *s);
    s->name = link_dup(name);
    s->sec = sec;
    s->off = off;
    s->bind = bind;
    s->type = type;
    s->size = size;
    return (int)img->n_dbg_syms++;
}

bool link_reloc_add(LinkImage *img, int sec, LinkRelocKind kind, uint32_t off, int64_t addend,
                    const char *sym, int target_sec) {
    if (sec < 0 || (size_t)sec >= img->n_secs) {
        return false;
    }
    LinkOutSection *s = &img->secs[sec];
    if (s->n_relocs == s->cap_relocs) {
        size_t cap = s->cap_relocs ? s->cap_relocs * 2 : 8;
        s->relocs = (LinkReloc *)tatum_xrealloc(s->relocs, cap * sizeof *s->relocs);
        s->cap_relocs = cap;
    }
    LinkReloc *r = &s->relocs[s->n_relocs++];
    memset(r, 0, sizeof *r);
    r->kind = kind;
    r->offset = off;
    r->addend = addend;
    r->sym = sym ? link_dup(sym) : NULL;
    r->target_sec = target_sec;
    r->frame_kind = LINK_FRAME_TARGET;
    r->frame_sec = -1;
    r->frame_grp = -1;
    return true;
}
