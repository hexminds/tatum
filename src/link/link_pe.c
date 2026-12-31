/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "link_internal.h"

#include "alloc.h"
#include "diag.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static size_t build_order(const LinkImage *img, size_t *order, bool placeholders) {
    static const char *fixed[] = {".text",    ".rdata", ".tatum.symtab", ".tatum.strtab",
                                  ".data",    ".bss",   ".idata",        ".debug$S",
                                  ".debug$T", ".edata", ".reloc"};
    bool *used = (bool *)tatum_xmalloc((img->n_secs ? img->n_secs : 1) * sizeof *used);
    memset(used, 0, (img->n_secs ? img->n_secs : 1) * sizeof *used);
    size_t n = 0;
    for (size_t f = 0; f < sizeof fixed / sizeof fixed[0]; f++) {
        for (size_t i = 0; i < img->n_secs; i++) {
            if (!used[i] && strcmp(img->secs[i].name, fixed[f]) == 0) {
                /* 空节不写进 PE；.text 例外，保留以保证 BaseOfCode 有效。
                 * .edata/.reloc (ADR-0280) are included whenever present so the
                 * layout passes can assign their rvas before their contents exist; the
                 * final build (placeholders == false) drops them again when empty. */
                if (img->secs[i].size > 0 || strcmp(img->secs[i].name, ".text") == 0 ||
                    (placeholders && (strcmp(img->secs[i].name, ".edata") == 0 ||
                                      strcmp(img->secs[i].name, ".reloc") == 0))) {
                    order[n++] = i;
                }
                used[i] = true;
                break;
            }
        }
    }
    for (size_t i = 0; i < img->n_secs; i++) {
        if (!used[i] && img->secs[i].size > 0) {
            order[n++] = i;
            used[i] = true;
        }
    }
    free(used);
    return n;
}

static uint32_t fixed_flags(const char *name, bool bss) {
    if (strcmp(name, ".text") == 0) {
        return 0x60000020u;
    }
    if (strcmp(name, ".rdata") == 0 || strcmp(name, ".pdata") == 0 || strcmp(name, ".xdata") == 0 ||
        strcmp(name, ".tatum.symtab") == 0 || strcmp(name, ".tatum.strtab") == 0 ||
        strcmp(name, ".edata") == 0 || strcmp(name, ".reloc") == 0) {
        return 0x40000040u;
    }
    if (strcmp(name, ".bss") == 0 || bss) {
        return 0xC0000080u;
    }
    if (strcmp(name, ".debug$S") == 0 || strcmp(name, ".debug$T") == 0) {
        /* ADR-0282 D7：CodeView 数据节只读、可丢弃、不参与运行时映像。 */
        return 0x40000240u; /* CNT_INITIALIZED_DATA | LNK_INFO | MEM_READ */
    }
    return 0xC0000040u;
}

static int pe_section_number(const LinkImage *img, int sec_idx) {
    if (sec_idx < 0 || (size_t)sec_idx >= img->n_secs) {
        return -1;
    }
    size_t *order = (size_t *)tatum_xmalloc((img->n_secs ? img->n_secs : 1) * sizeof *order);
    size_t n = build_order(img, order, false);
    int num = -1;
    for (size_t k = 0; k < n; k++) {
        if ((int)order[k] == sec_idx) {
            num = (int)(k + 1);
            break;
        }
    }
    free(order);
    return num;
}

static void ensure_sections(LinkImage *img) {
    static const struct {
        const char *name;
        uint32_t align;
        bool bss;
    } fixed[] = {
        {".text", 16, false},
        {".rdata", 8, false},
        {".data", 8, false},
        {".bss", 16, true},
    };
    for (size_t i = 0; i < sizeof fixed / sizeof fixed[0]; i++) {
        int idx = -1;
        for (size_t s = 0; s < img->n_secs; s++) {
            if (strcmp(img->secs[s].name, fixed[i].name) == 0) {
                idx = (int)s;
                break;
            }
        }
        if (idx < 0) {
            link_section_find_or_add(img, fixed[i].name, fixed_flags(fixed[i].name, fixed[i].bss),
                                     fixed[i].align, fixed[i].bss);
        }
    }
}

/* Assign section RVAs / file offsets in build order (PE layout pass). */
static bool pe_assign_offsets(LinkImage *img, const size_t *order, size_t n) {
    uint32_t rva_cursor = 0x1000;
    uint32_t file_cursor = img->size_of_headers;
    for (size_t k = 0; k < n; k++) {
        LinkOutSection *s = &img->secs[order[k]];
        s->flags = fixed_flags(s->name, s->bss);
        s->rva = link_align_up(rva_cursor, 0x1000);
        if (s->bss) {
            s->file_off = 0;
            s->raw_size = 0;
        } else {
            s->file_off = link_align_up(file_cursor, 0x200);
            s->raw_size = link_align_up((uint32_t)s->size, 0x200);
            file_cursor = s->file_off + s->raw_size;
        }
        rva_cursor = s->rva + (uint32_t)(s->size ? s->size : 1);
    }
    img->size_of_image = link_align_up(rva_cursor, 0x1000);
    if (img->size_of_image < rva_cursor) {
        diag_error_c("LK008", "tatum-link", 0, "image layout overflows 32 bits");
        return false;
    }
    return true;
}

typedef struct {
    uint32_t page;
    uint16_t off;
    uint16_t type;
} PeRelocEntry;

static int cmp_pe_reloc(const void *a, const void *b) {
    const PeRelocEntry *x = (const PeRelocEntry *)a;
    const PeRelocEntry *y = (const PeRelocEntry *)b;
    if (x->page != y->page) {
        return x->page < y->page ? -1 : 1;
    }
    if (x->off != y->off) {
        return x->off < y->off ? -1 : 1;
    }
    return 0;
}

/* Build the .reloc base relocation table (ADR-0280 D2) from absolute-VA
 * relocations: ADDR64 -> DIR64 (10) on PE32+, ADDR32 -> HIGHLOW (3) on PE32.
 * Blocks are ordered by ascending page RVA and offset; odd entry counts are
 * padded with a zero entry. */
static bool pe_reloc_build(LinkImage *img) {
    int idx = -1;
    for (size_t i = 0; i < img->n_secs; i++) {
        if (strcmp(img->secs[i].name, ".reloc") == 0) {
            idx = (int)i;
            break;
        }
    }
    if (idx < 0) {
        diag_error_c("LK008", "tatum-link", 0, "missing .reloc section");
        return false;
    }
    LinkOutSection *rs = &img->secs[idx];
    size_t cap = 0;
    for (size_t i = 0; i < img->n_secs; i++) {
        cap += img->secs[i].n_relocs;
    }
    PeRelocEntry *ents = (PeRelocEntry *)tatum_xmalloc((cap ? cap : 1) * sizeof *ents);
    size_t n = 0;
    for (size_t i = 0; i < img->n_secs; i++) {
        const LinkOutSection *s = &img->secs[i];
        for (size_t r = 0; r < s->n_relocs; r++) {
            const LinkReloc *rel = &s->relocs[r];
            uint16_t type;
            if (img->bits == 64 && rel->kind == LINK_R_ADDR64) {
                type = 10; /* IMAGE_REL_BASED_DIR64 */
            } else if (img->bits == 32 && rel->kind == LINK_R_ADDR32) {
                type = 3; /* IMAGE_REL_BASED_HIGHLOW */
            } else {
                continue;
            }
            uint32_t va_off = s->rva + rel->offset;
            ents[n].page = va_off & ~0xFFFu;
            ents[n].off = (uint16_t)(va_off & 0xFFFu);
            ents[n].type = type;
            n++;
        }
    }
    if (n > 1) {
        qsort(ents, n, sizeof *ents, cmp_pe_reloc);
    }
    size_t total = 0;
    for (size_t i = 0; i < n;) {
        size_t j = i;
        while (j < n && ents[j].page == ents[i].page) {
            j++;
        }
        size_t cnt = j - i;
        total += 8 + 2 * cnt + ((cnt & 1u) ? 2 : 0);
        i = j;
    }
    uint8_t *buf = (uint8_t *)tatum_xmalloc(total ? total : 1);
    memset(buf, 0, total ? total : 1);
    size_t pos = 0;
    for (size_t i = 0; i < n;) {
        size_t j = i;
        while (j < n && ents[j].page == ents[i].page) {
            j++;
        }
        size_t cnt = j - i;
        size_t block = 8 + 2 * cnt + ((cnt & 1u) ? 2 : 0);
        link_wr32(buf + pos, ents[i].page);
        link_wr32(buf + pos + 4, (uint32_t)block);
        for (size_t k = 0; k < cnt; k++) {
            uint16_t e = (uint16_t)((ents[i + k].type << 12) | ents[i + k].off);
            link_wr16(buf + pos + 8 + k * 2, e);
        }
        pos += block;
        i = j;
    }
    free(ents);
    free(rs->data);
    rs->data = buf;
    rs->size = total;
    return true;
}

bool link_layout(LinkImage *img, const char *entry) {
    ensure_sections(img);
    if (img->pe_shared) {
        link_section_find_or_add(img, ".edata", 0x40000040u, 4, false);
    }
    if (img->pe_reloc) {
        link_section_find_or_add(img, ".reloc", 0x40000040u, 4, false);
    }
    size_t *order = (size_t *)tatum_xmalloc((img->n_secs ? img->n_secs : 1) * sizeof *order);
    size_t n = build_order(img, order, true);
    if (n > 96) {
        diag_error_c("LK008", "tatum-link", 0, "too many sections for PE (%u)", (unsigned)n);
        free(order);
        return false;
    }
    uint32_t optsz = img->bits == 32 ? 0xE0 : 0xF0;
    uint32_t headers = 0x40 + 4 + 20 + optsz + 40 * (uint32_t)n;
    img->size_of_headers = link_align_up(headers, 0x200);
    if (!pe_assign_offsets(img, order, n)) {
        free(order);
        return false;
    }
    if (img->pe_shared) {
        if (!link_export_finalize(img)) {
            free(order);
            return false;
        }
        if (!link_pe_edata_build(img)) {
            free(order);
            return false;
        }
    }
    if (img->pe_reloc) {
        if (!pe_reloc_build(img)) {
            free(order);
            return false;
        }
    }
    if (img->pe_shared || img->pe_reloc) {
        /* Sizes of .edata/.reloc are now known: recompute the layout and
         * rebuild the two contents against the final section RVAs. */
        if (!pe_assign_offsets(img, order, n)) {
            free(order);
            return false;
        }
        if (img->pe_shared && !link_pe_edata_build(img)) {
            free(order);
            return false;
        }
        if (img->pe_reloc && !pe_reloc_build(img)) {
            free(order);
            return false;
        }
    }
    if (img->coff) {
        if (!link_tatum_merge(img)) {
            free(order);
            return false;
        }
        link_synth_resolve(img);
    }
    if (entry && entry[0]) {
        int si = link_sym_find(img, entry);
        if (si < 0 || img->syms[si].sec < 0) {
            diag_error_c("LK010", "tatum-link", 0, "entry symbol '%s' is not defined", entry);
            free(order);
            return false;
        }
        const LinkSym *s = &img->syms[si];
        uint64_t rva = (uint64_t)img->secs[s->sec].rva + s->off;
        if (rva > 0xFFFFFFFFull) {
            diag_error_c("LK008", "tatum-link", 0, "entry address overflows");
            free(order);
            return false;
        }
        img->entry_rva = (uint32_t)rva;
    } else if (img->pe_shared) {
        img->entry_rva = 0; /* DLL: -e is optional (ADR-0280 D1) */
    } else {
        diag_error_c("LK010", "tatum-link", 0, "entry symbol '%s' is not defined",
                     entry ? entry : "");
        free(order);
        return false;
    }
    free(order);
    return true;
}

bool link_relocs_apply(LinkImage *img) {
    for (size_t i = 0; i < img->n_secs; i++) {
        LinkOutSection *s = &img->secs[i];
        for (size_t r = 0; r < s->n_relocs; r++) {
            LinkReloc *rel = &s->relocs[r];
            size_t width = rel->kind == LINK_R_ADDR64    ? 8
                           : rel->kind == LINK_R_SECTION ? 2
                           : rel->kind == LINK_R_FAR32   ? 6
                           : rel->kind == LINK_R_SEG32   ? 2
                                                         : 4;
            if (!s->data || (uint64_t)rel->offset + width > s->size) {
                diag_error_c("LK008", "tatum-link", 0, "relocation outside section '%s'", s->name);
                return false;
            }
            int64_t base = (int64_t)img->image_base;
            int64_t S = 0;
            uint64_t target_off = 0;
            if (rel->kind == LINK_R_SECTION || rel->kind == LINK_R_SECREL) {
                int ts = rel->target_sec;
                if (ts >= 0) {
                    S = (int64_t)link_sec_vma(img, ts);
                } else {
                    int si = link_sym_find(img, rel->sym);
                    if (si < 0 || img->syms[si].sec < 0) {
                        diag_error_c("LK005", "tatum-link", 0, "undefined symbol '%s'",
                                     rel->sym ? rel->sym : "?");
                        return false;
                    }
                    const LinkSym *sym = &img->syms[si];
                    target_off = sym->off;
                    S = (int64_t)link_sym_vma(img, sym);
                }
            } else if (!rel->sym && rel->target_sec >= 0 && (size_t)rel->target_sec < img->n_secs) {
                /* OMF 段内目标：addend 已含目标节内偏移（ADR-0225 D5）。 */
                S = (int64_t)link_sec_vma(img, rel->target_sec);
            } else {
                int si = link_sym_find(img, rel->sym);
                if (si < 0 || img->syms[si].sec == -1) {
                    diag_error_c("LK005", "tatum-link", 0, "undefined symbol '%s'",
                                 rel->sym ? rel->sym : "?");
                    return false;
                }
                const LinkSym *sym = &img->syms[si];
                target_off = sym->off;
                S = (int64_t)link_sym_vma(img, sym);
            }
            int64_t P = (int64_t)(link_sec_vma(img, (int)i) + rel->offset);
            uint8_t *field = s->data + rel->offset;
            switch (rel->kind) {
            case LINK_R_ADDR64: {
                link_wr64(field, (uint64_t)(S + rel->addend));
                break;
            }
            case LINK_R_ADDR32: {
                int64_t v = S + rel->addend;
                if (v < 0 || v > 0xFFFFFFFFll) {
                    diag_error_c("LK008", "tatum-link", 0, "ADDR32 relocation overflows in '%s'",
                                 s->name);
                    return false;
                }
                link_wr32(field, (uint32_t)v);
                break;
            }
            case LINK_R_ADDR32NB: {
                int64_t v = (S - base) + rel->addend;
                if (v < 0 || v > 0xFFFFFFFFll) {
                    diag_error_c("LK008", "tatum-link", 0, "ADDR32NB relocation overflows in '%s'",
                                 s->name);
                    return false;
                }
                link_wr32(field, (uint32_t)v);
                break;
            }
            case LINK_R_REL32: {
                int64_t v = S + rel->addend - (P + 4);
                if (v < INT32_MIN || v > INT32_MAX) {
                    diag_error_c("LK008", "tatum-link", 0, "REL32 relocation overflows in '%s'",
                                 s->name);
                    return false;
                }
                link_wr32(field, (uint32_t)(int32_t)v);
                break;
            }
            case LINK_R_SECTION: {
                int ts = rel->target_sec;
                if (ts < 0 && rel->sym) {
                    int si = link_sym_find(img, rel->sym);
                    if (si >= 0) {
                        ts = img->syms[si].sec;
                    }
                }
                int num = pe_section_number(img, ts);
                if (num < 1 || num > 0xFFFF) {
                    diag_error_c("LK008", "tatum-link", 0, "SECTION relocation is invalid");
                    return false;
                }
                link_wr16(field, (uint16_t)num);
                break;
            }
            case LINK_R_SECREL: {
                link_wr32(field, (uint32_t)(target_off + rel->addend));
                break;
            }
            case LINK_R_FAR32: {
                /* 48 位远指针（ADR-0229 D5）：偏移写 VA，选择子在平坦
                 * PE32 中没有语义，固定写 0。 */
                int64_t v = S + rel->addend;
                if (v < 0 || v > 0xFFFFFFFFll) {
                    diag_error_c("LK008", "tatum-link", 0,
                                 "far pointer relocation overflows in '%s'", s->name);
                    return false;
                }
                link_wr32(field, (uint32_t)v);
                link_wr16(field + 4, 0);
                break;
            }
            case LINK_R_SEG32: {
                /* NASM 远调用对象的选择子半条：目标只做校验。 */
                link_wr16(field, 0);
                break;
            }
            case LINK_R_BASE32: {
                /* 32 位段基址（LOC=13）：平坦 PE32 没有基址语义。 */
                link_wr32(field, 0);
                break;
            }
            case LINK_R_PC32:
            case LINK_R_PLT32:
            case LINK_R_ABS32S:
            case LINK_R_ABS16:
            case LINK_R_ABS8:
            case LINK_R_PC16:
            case LINK_R_SEG16:
            case LINK_R_FAR16:
            case LINK_R_GOTPCREL:
            case LINK_R_GOTPC32:
            case LINK_R_GOTOFF64:
                /* 这些重定位类型不产生于 PE32/COFF 输入路径；保持既有的忽略语义。 */
                break;
            }
        }
    }
    return true;
}

static void put_zero(SBuf *b, size_t n) {
    static const char zeros[16] = {0};
    while (n > 0) {
        size_t k = n > sizeof zeros ? sizeof zeros : n;
        sbuf_putn(b, zeros, k);
        n -= k;
    }
}

bool link_pe_build(const LinkImage *img, uint16_t subsystem, SBuf *out) {
    size_t *order = (size_t *)tatum_xmalloc((img->n_secs ? img->n_secs : 1) * sizeof *order);
    size_t n = build_order(img, order, false);
    if (n > 96) {
        free(order);
        return false;
    }
    uint32_t size_of_code = 0;
    uint32_t size_of_init = 0;
    uint32_t size_of_uninit = 0;
    uint32_t base_of_code = 0;
    const LinkOutSection *idata = NULL;
    const LinkOutSection *pdata = NULL;
    const LinkOutSection *edata = NULL;
    const LinkOutSection *reloc = NULL;
    for (size_t k = 0; k < n; k++) {
        const LinkOutSection *s = &img->secs[order[k]];
        if (s->bss) {
            size_of_uninit += (uint32_t)s->size;
        } else if (s->flags & 0x20u) {
            size_of_code += s->raw_size;
        } else {
            size_of_init += s->raw_size;
        }
        if (strcmp(s->name, ".text") == 0) {
            base_of_code = s->rva;
        }
        if (strcmp(s->name, ".idata") == 0) {
            idata = s;
        }
        if (strcmp(s->name, ".pdata") == 0) {
            pdata = s;
        }
        if (strcmp(s->name, ".edata") == 0) {
            edata = s;
        }
        if (strcmp(s->name, ".reloc") == 0) {
            reloc = s;
        }
    }

    bool is32 = img->bits == 32;
    uint32_t base_of_data = 0;
    for (size_t k = 0; k < n; k++) {
        if (strcmp(img->secs[order[k]].name, ".data") == 0) {
            base_of_data = img->secs[order[k]].rva;
        }
    }

    uint8_t dos[64];
    memset(dos, 0, sizeof dos);
    dos[0] = 'M';
    dos[1] = 'Z';
    link_wr32(dos + 0x3C, 0x40);
    sbuf_putn(out, (const char *)dos, sizeof dos);
    sbuf_putn(out, "PE\0\0", 4);

    uint8_t coff[20];
    memset(coff, 0, sizeof coff);
    link_wr16(coff + 0, is32 ? 0x014C : 0x8664);
    link_wr16(coff + 2, (uint16_t)n);
    link_wr32(coff + 4, 0); /* TimeDateStamp：可复现 */
    link_wr32(coff + 8, 0);
    link_wr32(coff + 12, 0);
    link_wr16(coff + 16, is32 ? 0xE0 : 0xF0);
    {
        uint16_t chars = is32 ? 0x0102u : 0x0022u; /* EXECUTABLE | (32BIT / LAA) */
        if (!reloc || reloc->size == 0) {
            chars |= 0x0001u; /* IMAGE_FILE_RELOCS_STRIPPED */
        }
        if (img->pe_shared) {
            chars |= 0x2000u; /* IMAGE_FILE_DLL */
        }
        link_wr16(coff + 18, chars);
    }
    sbuf_putn(out, (const char *)coff, sizeof coff);

    uint8_t opt[0xF0];
    memset(opt, 0, sizeof opt);
    link_wr16(opt + 0, is32 ? 0x10B : 0x20B);
    opt[2] = 1; /* MajorLinkerVersion */
    link_wr32(opt + 4, size_of_code);
    link_wr32(opt + 8, size_of_init);
    link_wr32(opt + 12, size_of_uninit);
    link_wr32(opt + 16, img->entry_rva);
    link_wr32(opt + 20, base_of_code);
    uint32_t dd;
    if (is32) {
        link_wr32(opt + 24, base_of_data);
        if (img->image_base > 0xFFFFFFFFull) {
            free(order);
            return false;
        }
        link_wr32(opt + 28, (uint32_t)img->image_base);
        link_wr32(opt + 32, 0x1000);
        link_wr32(opt + 36, 0x200);
        link_wr16(opt + 40, 6);
        link_wr16(opt + 48, 6);
        link_wr32(opt + 56, img->size_of_image);
        link_wr32(opt + 60, img->size_of_headers);
        link_wr32(opt + 64, 0); /* CheckSum */
        link_wr16(opt + 68, subsystem);
        link_wr16(opt + 70, 0);
        link_wr32(opt + 72, 0x100000);
        link_wr32(opt + 76, 0x1000);
        link_wr32(opt + 80, 0x100000);
        link_wr32(opt + 84, 0x1000);
        link_wr32(opt + 88, 0);
        link_wr32(opt + 92, 16);
        dd = 96;
    } else {
        link_wr64(opt + 24, img->image_base);
        link_wr32(opt + 32, 0x1000);
        link_wr32(opt + 36, 0x200);
        link_wr16(opt + 40, 6);
        link_wr16(opt + 48, 6);
        link_wr32(opt + 56, img->size_of_image);
        link_wr32(opt + 60, img->size_of_headers);
        link_wr32(opt + 64, 0); /* CheckSum */
        link_wr16(opt + 68, subsystem);
        link_wr16(opt + 70, 0);
        link_wr64(opt + 72, 0x100000);
        link_wr64(opt + 80, 0x1000);
        link_wr64(opt + 88, 0x100000);
        link_wr64(opt + 96, 0x1000);
        link_wr32(opt + 104, 0);
        link_wr32(opt + 108, 16);
        dd = 112;
    }
    if (idata && img->n_imports > 0) {
        link_wr32(opt + dd + 8 * 1, idata->rva + img->import_dir_off);
        link_wr32(opt + dd + 8 * 1 + 4, img->import_dir_size);
        link_wr32(opt + dd + 8 * 12, idata->rva + img->iat_off);
        link_wr32(opt + dd + 8 * 12 + 4, img->iat_size);
    }
    if (!is32 && pdata && pdata->size > 0) {
        link_wr32(opt + dd + 8 * 3, pdata->rva);
        link_wr32(opt + dd + 8 * 3 + 4, (uint32_t)pdata->size);
    }
    if (edata && edata->size > 0) {
        link_wr32(opt + dd + 8 * 0, edata->rva);
        link_wr32(opt + dd + 8 * 0 + 4, (uint32_t)edata->size);
    }
    if (reloc && reloc->size > 0) {
        link_wr32(opt + dd + 8 * 5, reloc->rva);
        link_wr32(opt + dd + 8 * 5 + 4, (uint32_t)reloc->size);
    }
    sbuf_putn(out, (const char *)opt, is32 ? 0xE0 : 0xF0);

    for (size_t k = 0; k < n; k++) {
        const LinkOutSection *s = &img->secs[order[k]];
        uint8_t sh[40];
        memset(sh, 0, sizeof sh);
        size_t name_len = strlen(s->name);
        memcpy(sh, s->name, name_len > 8 ? 8 : name_len);
        link_wr32(sh + 8, (uint32_t)s->size);
        link_wr32(sh + 12, s->rva);
        link_wr32(sh + 16, s->raw_size);
        link_wr32(sh + 20, s->file_off);
        link_wr32(sh + 36, s->flags);
        sbuf_putn(out, (const char *)sh, sizeof sh);
    }
    if (out->len < img->size_of_headers) {
        put_zero(out, img->size_of_headers - out->len);
    }
    for (size_t k = 0; k < n; k++) {
        const LinkOutSection *s = &img->secs[order[k]];
        if (s->bss) {
            continue;
        }
        if (out->len > s->file_off) {
            free(order);
            return false;
        }
        if (out->len < s->file_off) {
            put_zero(out, s->file_off - out->len);
        }
        sbuf_putn(out, (const char *)s->data, s->size);
        put_zero(out, s->raw_size - s->size);
    }
    free(order);
    return true;
}

bool link_pe_write_file(const LinkImage *img, uint16_t subsystem, const char *path) {
    SBuf out;
    sbuf_init(&out);
    if (!link_pe_build(img, subsystem, &out)) {
        sbuf_free(&out);
        diag_error_c("LK011", path ? path : "tatum-link", 0, "cannot build PE image");
        return false;
    }
    FILE *f = fopen_utf8(path, "wb");
    if (!f) {
        sbuf_free(&out);
        diag_error_c("LK011", path ? path : "tatum-link", 0, "cannot open output file");
        return false;
    }
    size_t written = fwrite(out.data, 1, out.len, f);
    bool ok = written == out.len;
    if (fclose(f) != 0) {
        ok = false;
    }
    sbuf_free(&out);
    if (!ok) {
        diag_error_c("LK011", path ? path : "tatum-link", 0, "cannot write output file");
        return false;
    }
    return true;
}
