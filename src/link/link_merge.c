/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "link_internal.h"

#include "alloc.h"
#include "diag.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* link_merge.c: linker merge policy: boundary-symbol resolution, reflect
 * metadata merge, common symbols and OMF groups. The shared object-image
 * primitives live in link_image.c (TC-420). */

static char *link_dup(const char *s) { return str_dup(s ? s : ""); }

bool link_image_add_needed(LinkImage *img, const char *name) {
    if (!name || !name[0]) {
        return true;
    }
    for (size_t i = 0; i < img->n_needed; i++) {
        if (strcmp(img->needed[i], name) == 0) {
            return true;
        }
    }
    if (img->n_needed == img->cap_needed) {
        size_t cap = img->cap_needed ? img->cap_needed * 2 : 8;
        img->needed = (char **)tatum_xrealloc(img->needed, cap * sizeof *img->needed);
        img->cap_needed = cap;
    }
    img->needed[img->n_needed++] = link_dup(name);
    return true;
}

/* 按名字找输出节（b 为格式别名，例如 PE 的 .rdata）。 */
static int link_sec_find_name(const LinkImage *img, const char *a, const char *b) {
    for (size_t i = 0; i < img->n_secs; i++) {
        if ((a && strcmp(img->secs[i].name, a) == 0) || (b && strcmp(img->secs[i].name, b) == 0)) {
            return (int)i;
        }
    }
    return -1;
}

/* reflect 元数据合并（ADR-0251 D6）：同一输入对象的 .tatum.strtab 在合并后的
 * 字符串表里的基址加到该对象每条记录的 name_off 上；记录顺序即输入顺序。 */
bool link_tatum_merge(LinkImage *img) {
    if (img->tatum_merged) {
        return true;
    }
    img->tatum_merged = true;
    if (img->n_tatum_symtab_chunks == 0) {
        return true;
    }
    int sym_idx = -1;
    for (size_t i = 0; i < img->n_secs; i++) {
        if (strcmp(img->secs[i].name, ".tatum.symtab") == 0) {
            sym_idx = (int)i;
            break;
        }
    }
    if (sym_idx < 0) {
        diag_error_c("LK008", "tatum-link", 0, "missing '.tatum.symtab' section");
        return false;
    }
    LinkOutSection *sym = &img->secs[sym_idx];
    for (size_t c = 0; c < img->n_tatum_symtab_chunks; c++) {
        const LinkTatumChunk *ch = &img->tatum_symtab_chunks[c];
        if (ch->len % 24 != 0) {
            diag_error_c("LK008", "tatum-link", 0,
                         "malformed .tatum.symtab section (size %zu is not a multiple of 24)",
                         ch->len);
            return false;
        }
        const LinkTatumChunk *st = NULL;
        for (size_t k = 0; k < img->n_tatum_strtab_chunks; k++) {
            if (img->tatum_strtab_chunks[k].input == ch->input) {
                st = &img->tatum_strtab_chunks[k];
                break;
            }
        }
        if (!st) {
            diag_error_c("LK008", "tatum-link", 0,
                         ".tatum.symtab input has no matching .tatum.strtab section");
            return false;
        }
        if (!sym->data || (uint64_t)ch->base + ch->len > sym->size) {
            diag_error_c("LK008", "tatum-link", 0,
                         ".tatum.symtab chunk lies outside the merged section");
            return false;
        }
        for (size_t off = 0; off < ch->len; off += 24) {
            uint8_t *rec = sym->data + ch->base + off;
            uint32_t noff = link_rd32(rec + 16);
            if (noff >= st->len) {
                diag_error_c("LK008", "tatum-link", 0,
                             ".tatum.symtab name offset %u is outside the object's string table",
                             (unsigned)noff);
                return false;
            }
            uint64_t adj = (uint64_t)noff + st->base;
            if (adj > 0xFFFFFFFFull) {
                diag_error_c("LK008", "tatum-link", 0,
                             ".tatum.symtab name offset overflows 32 bits");
                return false;
            }
            link_wr32(rec + 16, (uint32_t)adj);
        }
    }
    return true;
}

void link_synth_resolve(LinkImage *img) {
    if (img->script_mode) {
        link_script_synth_resolve(img);
        return;
    }
    bool any = false;
    for (size_t i = 0; i < img->n_syms; i++) {
        if (img->syms[i].synth && !img->syms[i].common) {
            any = true;
            break;
        }
    }
    if (!any) {
        return;
    }
    uint64_t base = img->image_base;
    uint64_t cursor = base + img->size_of_headers;
    int t = link_sec_find_name(img, ".text", NULL);
    int ro = link_sec_find_name(img, ".rodata", ".rdata");
    int da = link_sec_find_name(img, ".data", NULL);
    int bs = link_sec_find_name(img, ".bss", NULL);
    int tst = link_sec_find_name(img, ".tatum.symtab", NULL);
    int tstr = link_sec_find_name(img, ".tatum.strtab", NULL);
    uint64_t tss = 0, tse = 0, strs = 0, stre = 0;
    if (tst >= 0 && img->secs[tst].size > 0) {
        tss = base + img->secs[tst].rva;
        tse = tss + img->secs[tst].size;
    }
    if (tstr >= 0 && img->secs[tstr].size > 0) {
        strs = base + img->secs[tstr].rva;
        stre = strs + img->secs[tstr].size;
    }

    /* .text 即使为空也保留布局位置；其余节 size==0 视为缺失（ADR-0245 D3）。 */
    uint64_t ts, te, rs, re, ds, de, bss, bse;
    bool present = t >= 0 && (img->secs[t].size > 0 || img->secs[t].rva != 0);
    if (present) {
        ts = base + img->secs[t].rva;
        te = ts + img->secs[t].size;
    } else {
        ts = te = cursor;
    }
    cursor = te;
    present = ro >= 0 && img->secs[ro].size > 0;
    if (present) {
        rs = base + img->secs[ro].rva;
        re = rs + img->secs[ro].size;
    } else {
        rs = re = cursor;
    }
    cursor = re;
    present = da >= 0 && img->secs[da].size > 0;
    if (present) {
        ds = base + img->secs[da].rva;
        de = ds + img->secs[da].size;
    } else {
        ds = de = cursor;
    }
    cursor = de;
    present = bs >= 0 && img->secs[bs].size > 0;
    if (present) {
        bss = base + img->secs[bs].rva;
        bse = bss + img->secs[bs].size;
    } else {
        bss = bse = cursor;
    }
    cursor = bse;

    /* --keep-section boundary symbols (ADR-0279 D5). */
    char keep_start[64][300], keep_stop[64][300];
    uint64_t keep_s[64], keep_e[64];
    size_t n_keep = img->n_keep_section < 64 ? img->n_keep_section : 64;
    for (size_t k = 0; k < n_keep; k++) {
        char stem[256];
        keep_start[k][0] = '\0';
        keep_stop[k][0] = '\0';
        if (!link_keep_stem(img->keep_section[k], stem, sizeof stem)) {
            continue;
        }
        snprintf(keep_start[k], sizeof keep_start[k], "__start_%s", stem);
        snprintf(keep_stop[k], sizeof keep_stop[k], "__stop_%s", stem);
        int kidx = -1;
        for (size_t i = 0; i < img->n_secs; i++) {
            if (strcmp(img->secs[i].name, img->keep_section[k]) == 0) {
                kidx = (int)i;
                break;
            }
        }
        if (kidx >= 0) {
            keep_s[k] = link_sec_vma(img, kidx);
            keep_e[k] = keep_s[k] + img->secs[kidx].size;
        } else {
            keep_s[k] = keep_e[k] = cursor;
        }
    }

    for (size_t i = 0; i < img->n_syms; i++) {
        LinkSym *s = &img->syms[i];
        if (!s->synth || s->common) {
            continue;
        }
        uint64_t v;
        if (strcmp(s->name, "__image_start") == 0) {
            v = base;
        } else if (strcmp(s->name, "__text_start") == 0) {
            v = ts;
        } else if (strcmp(s->name, "__text_end") == 0) {
            v = te;
        } else if (strcmp(s->name, "__rodata_start") == 0) {
            v = rs;
        } else if (strcmp(s->name, "__rodata_end") == 0) {
            v = re;
        } else if (strcmp(s->name, "__data_start") == 0) {
            v = ds;
        } else if (strcmp(s->name, "__data_end") == 0) {
            v = de;
        } else if (strcmp(s->name, "__bss_start") == 0) {
            v = bss;
        } else if (strcmp(s->name, "__bss_end") == 0) {
            v = bse;
        } else if (strcmp(s->name, "__tatum_symtab_start") == 0) {
            v = tss;
        } else if (strcmp(s->name, "__tatum_symtab_end") == 0) {
            v = tse;
        } else if (strcmp(s->name, "__tatum_strtab_start") == 0) {
            v = strs;
        } else if (strcmp(s->name, "__tatum_strtab_end") == 0) {
            v = stre;
        } else {
            v = cursor; /* _end / __kernel_end */
            for (size_t k = 0; k < n_keep; k++) {
                if (keep_start[k][0] && strcmp(s->name, keep_start[k]) == 0) {
                    v = keep_s[k];
                    break;
                }
                if (keep_stop[k][0] && strcmp(s->name, keep_stop[k]) == 0) {
                    v = keep_e[k];
                    break;
                }
            }
        }
        s->sec = -2;
        s->off = v;
    }
}

/* OMF 公共符号（ADR-0223 D11）：多次声明取最大 size 与最严对齐；已有
 * 真实定义时公共声明被忽略。解析阶段只登记，分配在布局前统一做。 */
int link_sym_add_common(LinkImage *img, const char *name, uint32_t size, uint32_t align) {
    int idx = link_sym_find(img, name);
    if (idx < 0) {
        idx = link_sym_add(img, name, -1, 0, 1, false);
        if (idx < 0) {
            return -1;
        }
    }
    LinkSym *s = &img->syms[idx];
    if (s->sec != -1) {
        return idx; /* 真实定义优先 */
    }
    if (!s->common) {
        s->common = true;
        s->common_size = size;
        s->common_align = align ? align : 1;
    } else {
        if (size > s->common_size) {
            s->common_size = size;
        }
        if (align > s->common_align) {
            s->common_align = align;
        }
    }
    if (s->bind != 2) {
        s->bind = 1;
    }
    return idx;
}

int link_group_find_or_add(LinkImage *img, const char *name) {
    for (size_t i = 0; i < img->n_groups; i++) {
        if (strcmp(img->groups[i].name, name) == 0) {
            return (int)i;
        }
    }
    if (img->n_groups == img->cap_groups) {
        size_t cap = img->cap_groups ? img->cap_groups * 2 : 4;
        img->groups = (LinkGroup *)tatum_xrealloc(img->groups, cap * sizeof *img->groups);
        memset(img->groups + img->cap_groups, 0, (cap - img->cap_groups) * sizeof *img->groups);
        img->cap_groups = cap;
    }
    LinkGroup *g = &img->groups[img->n_groups];
    memset(g, 0, sizeof *g);
    g->name = link_dup(name);
    return (int)img->n_groups++;
}

bool link_group_add_sec(LinkImage *img, int grp, int sec) {
    if (grp < 0 || (size_t)grp >= img->n_groups || sec < 0 || (size_t)sec >= img->n_secs) {
        return false;
    }
    LinkGroup *g = &img->groups[grp];
    for (size_t i = 0; i < g->n_secs; i++) {
        if (g->secs[i] == sec) {
            return true;
        }
    }
    if (g->n_secs == g->cap_secs) {
        size_t cap = g->cap_secs ? g->cap_secs * 2 : 4;
        g->secs = (int *)tatum_xrealloc(g->secs, cap * sizeof *g->secs);
        g->cap_secs = cap;
    }
    g->secs[g->n_secs++] = sec;
    return true;
}

int link_group_of_sec(const LinkImage *img, int sec) {
    if (!img || sec < 0) {
        return -1;
    }
    for (size_t i = 0; i < img->n_groups; i++) {
        for (size_t k = 0; k < img->groups[i].n_secs; k++) {
            if (img->groups[i].secs[k] == sec) {
                return (int)i;
            }
        }
    }
    return -1;
}

uint32_t link_group_base(const LinkImage *img, int grp) {
    if (!img || grp < 0 || (size_t)grp >= img->n_groups) {
        return 0;
    }
    const LinkGroup *g = &img->groups[grp];
    uint32_t base = 0xFFFFFFFFu;
    for (size_t i = 0; i < g->n_secs; i++) {
        int si = g->secs[i];
        if (si >= 0 && (size_t)si < img->n_secs && img->secs[si].rva < base) {
            base = img->secs[si].rva;
        }
    }
    return base == 0xFFFFFFFFu ? 0 : base;
}
