#include "link_internal.h"

#include "alloc.h"
#include "diag.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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
    for (size_t i = 0; i < img->n_dbg_syms; i++) {
        free(img->dbg_syms[i].name);
    }
    free(img->dbg_syms);
    free(img->tatum_symtab_chunks);
    free(img->tatum_strtab_chunks);
    free(img->bind_data);
    memset(img, 0, sizeof *img);
}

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

/* 记录 reflect 元数据节的一次追加（ADR-0251）：按输入对象编号分块，
 * 供 link_tatum_merge() 配对修正 name_off。 */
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

/* ADR-0245 D1：链接器合成边界符号的保留名；ADR-0251 D3 追加四个
 * reflect 元数据边界名。 */
static bool link_synth_name(const char *name) {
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
    return false;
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
    s->synth = sec == -1 && link_synth_name(name);
    return (int)img->n_syms++;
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

/* 保留原名的节：--section-first 列表（ADR-0246 D4）加上 reflect 元数据节
 * （ADR-0251，永远保留独立节，不折叠进 .rodata/.rdata）。 */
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
